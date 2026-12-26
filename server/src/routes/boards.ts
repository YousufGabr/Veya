import { Hono } from "hono";
import { z } from "zod";
import type { BoardSort } from "../db";
import {
  ALLOWED_ASSET_MIMES,
  HttpError,
  MAX_ASSETS_PER_BOARD,
  SHA256_HEX_RE,
  type ServerLimits,
} from "../env";
import { enforceRateLimit, RATE_LIMIT_RULES } from "../rateLimit";
import { deleteObjectsBestEffort } from "../storage";
import {
  generateId,
  parseJsonBody,
  requireGroupMember,
  toSharedBoardDto,
  type AppBindings,
} from "../util";

const assetMetaSchema = z.object({
  hash: z
    .string()
    .trim()
    .transform((v) => v.toLowerCase())
    .refine((v) => SHA256_HEX_RE.test(v), "Invalid SHA-256 hex digest"),
  mime: z
    .string()
    .trim()
    .transform((v) => v.toLowerCase())
    .refine((v) => ALLOWED_ASSET_MIMES.has(v), "Unsupported asset MIME type"),
  size: z.number().int().positive(),
});

const prepareSchema = z.object({
  sharedBoardId: z.string().trim().min(1).max(128).optional(),
  sourceBoardId: z.string().trim().min(1).max(128),
  title: z.string().trim().min(1).max(120),
  manifestSize: z.number().int().positive(),
  thumbnailSize: z.number().int().min(0).optional().default(0),
  assets: z.array(assetMetaSchema).max(MAX_ASSETS_PER_BOARD).optional().default([]),
});

const commitSchema = z.object({
  sharedBoardId: z.string().trim().min(1).max(128),
  sourceBoardId: z.string().trim().min(1).max(128),
  title: z.string().trim().min(1).max(120),
  version: z.number().int().positive(),
  manifestKey: z.string().trim().min(1).max(512),
  manifestSize: z.number().int().positive(),
  thumbnailKey: z.string().trim().min(1).max(512).nullable().optional().default(null),
  thumbnailSize: z.number().int().min(0).optional().default(0),
  assets: z.array(assetMetaSchema).max(MAX_ASSETS_PER_BOARD).optional().default([]),
});

function normalizeContentType(mime: string): string {
  const base = mime.split(";")[0]?.trim().toLowerCase() ?? "";
  return base === "binary/octet-stream" ? "application/octet-stream" : base;
}

function validateAssetsAndSizes(
  manifestSize: number,
  thumbnailSize: number,
  assets: Array<{ hash: string; mime: string; size: number }>,
  limits: ServerLimits,
): { assetBytesTotal: number; totalBoardBytes: number } {
  if (manifestSize > limits.maxBoardBytes) {
    throw new HttpError(413, "too_large", "Board manifest exceeds maximum board size");
  }
  if (thumbnailSize > limits.maxThumbnailBytes) {
    throw new HttpError(413, "too_large", "Board thumbnail exceeds maximum size");
  }

  const seenHashes = new Set<string>();
  let assetBytesTotal = 0;
  for (const asset of assets) {
    if (seenHashes.has(asset.hash)) {
      throw new HttpError(400, "invalid_data", `Duplicate asset hash: ${asset.hash}`);
    }
    seenHashes.add(asset.hash);
    if (asset.size > limits.maxAssetBytes) {
      throw new HttpError(
        413,
        "too_large",
        `Asset ${asset.hash} exceeds maximum asset size`,
      );
    }
    assetBytesTotal += asset.size;
  }

  if (manifestSize + assetBytesTotal > limits.maxBoardBytes) {
    throw new HttpError(413, "too_large", "Total board size exceeds maximum board size");
  }

  return {
    assetBytesTotal,
    totalBoardBytes: manifestSize + thumbnailSize + assetBytesTotal,
  };
}

function expectedManifestKey(sharedBoardId: string, version: number): string {
  return `boards/${sharedBoardId}/v${version}.wbshare`;
}

function expectedThumbnailKey(sharedBoardId: string, version: number): string {
  return `boards/${sharedBoardId}/v${version}.png`;
}

export const boardRoutes = new Hono<AppBindings>();

boardRoutes.get("/:gid/boards", async (c) => {
  const auth = c.get("auth");
  const repo = c.get("repo");
  const store = c.get("store");
  const limits = c.get("limits");
  const gid = c.req.param("gid");

  await requireGroupMember(repo, gid, auth.userId);

  const rawSort = (c.req.query("sort") ?? "updated").trim().toLowerCase();
  let sort: BoardSort;
  if (rawSort === "updated" || rawSort === "likes" || rawSort === "name") {
    sort = rawSort;
  } else {
    throw new HttpError(400, "invalid_data", "Invalid sort parameter (use updated, likes, or name)");
  }

  const searchQuery = (c.req.query("q") ?? "").slice(0, 120);
  const items = await repo.listBoards(gid, auth.userId, sort, searchQuery);

  const boards = await Promise.all(
    items.map(async ({ board, ownerName, ownerAvatarUrl, likedByMe }) => {
      const thumbnailUrl = board.thumbnailKey
        ? await store.presignGet(board.thumbnailKey, limits.presignTtlSeconds)
        : null;
      return toSharedBoardDto(board, ownerName, ownerAvatarUrl, likedByMe, thumbnailUrl);
    }),
  );

  return c.json({ boards });
});

boardRoutes.post("/:gid/boards/prepare", async (c) => {
  const auth = c.get("auth");
  const repo = c.get("repo");
  const store = c.get("store");
  const limits = c.get("limits");
  const rateLimiter = c.get("rateLimiter");
  const gid = c.req.param("gid");

  enforceRateLimit(
    rateLimiter,
    `boards:prepare:user:${auth.userId}`,
    RATE_LIMIT_RULES.boardPrepareUser,
  );

  const { group } = await requireGroupMember(repo, gid, auth.userId);
  const body = await parseJsonBody(c, prepareSchema);
  const { totalBoardBytes } = validateAssetsAndSizes(
    body.manifestSize,
    body.thumbnailSize,
    body.assets,
    limits,
  );

  const now = Date.now();
  const user = await repo.upsertUserFromClaims(auth, now);

  let sharedBoardId: string;
  let nextVersion: number;
  let previousSizeBytes = 0;

  if (body.sharedBoardId) {
    const existing = await repo.getBoard(gid, body.sharedBoardId);
    if (!existing) {
      throw new HttpError(404, "not_found", "Shared board not found in this group");
    }
    if (existing.ownerId !== auth.userId) {
      throw new HttpError(403, "forbidden", "Only the board owner can update this shared board");
    }
    sharedBoardId = existing._id;
    nextVersion = existing.version + 1;
    previousSizeBytes = existing.sizeBytes;
  } else {
    if (group.boardCount >= limits.maxBoardsPerGroup) {
      throw new HttpError(
        409,
        "quota_exceeded",
        `Group has reached the maximum of ${limits.maxBoardsPerGroup} shared boards`,
      );
    }
    sharedBoardId = generateId("sbd");
    nextVersion = 1;
  }

  const storageDelta = Math.max(0, totalBoardBytes - previousSizeBytes);
  if (user.storageUsedBytes + storageDelta > limits.maxUserStorageBytes) {
    throw new HttpError(413, "quota_exceeded", "User storage quota exceeded");
  }

  const manifestKey = expectedManifestKey(sharedBoardId, nextVersion);
  const manifestUrl = await store.presignPut(
    manifestKey,
    "application/octet-stream",
    body.manifestSize,
    limits.presignTtlSeconds,
  );

  let thumbnailUpload: {
    key: string;
    url: string;
    contentType: string;
    contentLength: number;
  } | null = null;
  if (body.thumbnailSize > 0) {
    const thumbnailKey = expectedThumbnailKey(sharedBoardId, nextVersion);
    const thumbnailUrl = await store.presignPut(
      thumbnailKey,
      "image/png",
      body.thumbnailSize,
      limits.presignTtlSeconds,
    );
    thumbnailUpload = {
      key: thumbnailKey,
      url: thumbnailUrl,
      contentType: "image/png",
      contentLength: body.thumbnailSize,
    };
  }

  const existingRefs = await repo.getAssetRefs(body.assets.map((a) => a.hash));
  const existingAssetHashes: string[] = [];
  const assetUploads: Array<{
    hash: string;
    key: string;
    url: string;
    contentType: string;
    contentLength: number;
  }> = [];

  for (const asset of body.assets) {
    const ref = existingRefs.get(asset.hash);
    if (ref?.verified) {
      if (ref.size !== asset.size) {
        throw new HttpError(
          400,
          "invalid_data",
          `Asset hash ${asset.hash} size mismatch against existing verified asset`,
        );
      }
      existingAssetHashes.push(asset.hash);
      continue;
    }

    const ensured = await repo.ensureUnverifiedAssetRef(asset, now);
    if (ensured.verified) {
      if (ensured.size !== asset.size) {
        throw new HttpError(
          400,
          "invalid_data",
          `Asset hash ${asset.hash} size mismatch against existing verified asset`,
        );
      }
      existingAssetHashes.push(asset.hash);
      continue;
    }

    const key = `assets/${asset.hash}`;
    const url = await store.presignPut(
      key,
      asset.mime,
      asset.size,
      limits.presignTtlSeconds,
    );
    assetUploads.push({
      hash: asset.hash,
      key,
      url,
      contentType: asset.mime,
      contentLength: asset.size,
    });
  }

  return c.json({
    sharedBoardId,
    version: nextVersion,
    expiresIn: limits.presignTtlSeconds,
    manifestUpload: {
      key: manifestKey,
      url: manifestUrl,
      contentType: "application/octet-stream",
      contentLength: body.manifestSize,
    },
    thumbnailUpload,
    assetUploads,
    existingAssetHashes,
  });
});

boardRoutes.post("/:gid/boards/commit", async (c) => {
  const auth = c.get("auth");
  const repo = c.get("repo");
  const store = c.get("store");
  const limits = c.get("limits");
  const gid = c.req.param("gid");

  await requireGroupMember(repo, gid, auth.userId);
  const body = await parseJsonBody(c, commitSchema);
  const { assetBytesTotal, totalBoardBytes } = validateAssetsAndSizes(
    body.manifestSize,
    body.thumbnailSize,
    body.assets,
    limits,
  );

  // Validate deterministic object keys
  const wantManifestKey = expectedManifestKey(body.sharedBoardId, body.version);
  if (body.manifestKey !== wantManifestKey) {
    throw new HttpError(400, "invalid_data", "Invalid manifestKey for board/version");
  }

  let verifiedThumbnailKey: string | null = null;
  if (body.thumbnailSize > 0) {
    const wantThumbKey = expectedThumbnailKey(body.sharedBoardId, body.version);
    if (body.thumbnailKey !== wantThumbKey) {
      throw new HttpError(400, "invalid_data", "Invalid thumbnailKey for board/version");
    }
    verifiedThumbnailKey = wantThumbKey;
  } else if (body.thumbnailKey !== null) {
    throw new HttpError(400, "invalid_data", "thumbnailKey must be null when thumbnailSize is 0");
  }

  // Verify ownership/version early before performing HEAD checks
  const existingBoard = await repo.getBoard(gid, body.sharedBoardId);
  if (existingBoard) {
    if (existingBoard.ownerId !== auth.userId) {
      throw new HttpError(403, "forbidden", "Only the board owner can update this shared board");
    }
    if (body.version !== existingBoard.version + 1) {
      throw new HttpError(
        409,
        "conflict",
        `Version conflict: expected ${existingBoard.version + 1}, got ${body.version}`,
      );
    }
  } else if (body.version !== 1) {
    throw new HttpError(409, "conflict", "New shared boards must start at version 1");
  }

  // HEAD-verify manifest
  const manifestHead = await store.head(wantManifestKey);
  if (!manifestHead) {
    throw new HttpError(400, "invalid_data", "Uploaded manifest object not found");
  }
  if (manifestHead.contentLength !== body.manifestSize) {
    throw new HttpError(
      400,
      "invalid_data",
      `Manifest size mismatch: expected ${body.manifestSize}, got ${manifestHead.contentLength}`,
    );
  }

  // HEAD-verify thumbnail if present
  if (verifiedThumbnailKey) {
    const thumbHead = await store.head(verifiedThumbnailKey);
    if (!thumbHead) {
      throw new HttpError(400, "invalid_data", "Uploaded thumbnail object not found");
    }
    if (thumbHead.contentLength !== body.thumbnailSize) {
      throw new HttpError(
        400,
        "invalid_data",
        `Thumbnail size mismatch: expected ${body.thumbnailSize}, got ${thumbHead.contentLength}`,
      );
    }
    if (thumbHead.contentType && normalizeContentType(thumbHead.contentType) !== "image/png") {
      throw new HttpError(400, "invalid_data", "Uploaded thumbnail content type must be image/png");
    }
  }

  // HEAD-verify unverified assets
  const existingRefs = await repo.getAssetRefs(body.assets.map((a) => a.hash));
  for (const asset of body.assets) {
    const ref = existingRefs.get(asset.hash);
    if (ref?.verified) {
      if (ref.size !== asset.size) {
        throw new HttpError(
          400,
          "invalid_data",
          `Asset hash ${asset.hash} size mismatch against existing verified asset`,
        );
      }
      continue;
    }

    const head = await store.head(`assets/${asset.hash}`);
    if (!head) {
      throw new HttpError(400, "invalid_data", `Uploaded asset ${asset.hash} not found`);
    }
    if (head.contentLength !== asset.size) {
      throw new HttpError(
        400,
        "invalid_data",
        `Asset ${asset.hash} size mismatch: expected ${asset.size}, got ${head.contentLength}`,
      );
    }
    if (
      head.contentType &&
      normalizeContentType(head.contentType) !== normalizeContentType(asset.mime)
    ) {
      throw new HttpError(
        400,
        "invalid_data",
        `Asset ${asset.hash} content type mismatch: expected ${asset.mime}, got ${head.contentType}`,
      );
    }
  }

  const now = Date.now();
  const user = await repo.upsertUserFromClaims(auth, now);

  const commitResult = await repo.commitBoard({
    sharedBoardId: body.sharedBoardId,
    groupId: gid,
    ownerId: auth.userId,
    sourceBoardId: body.sourceBoardId,
    title: body.title,
    version: body.version,
    manifestKey: wantManifestKey,
    manifestSize: body.manifestSize,
    thumbnailKey: verifiedThumbnailKey,
    thumbnailSize: body.thumbnailSize,
    assets: body.assets,
    assetBytesTotal,
    sizeBytes: totalBoardBytes,
    maxBoardsPerGroup: limits.maxBoardsPerGroup,
    maxUserStorageBytes: limits.maxUserStorageBytes,
    now,
  });

  if (commitResult.keysToDelete.length > 0) {
    await deleteObjectsBestEffort(store, commitResult.keysToDelete);
  }

  const [likedByMe, thumbnailUrl] = await Promise.all([
    commitResult.created
      ? Promise.resolve(false)
      : repo.hasUserLikedBoard(commitResult.board._id, auth.userId),
    commitResult.board.thumbnailKey
      ? store.presignGet(commitResult.board.thumbnailKey, limits.presignTtlSeconds)
      : Promise.resolve(null),
  ]);

  return c.json(
    {
      board: toSharedBoardDto(
        commitResult.board,
        user.displayName,
        user.avatarUrl,
        likedByMe,
        thumbnailUrl,
      ),
    },
    commitResult.created ? 201 : 200,
  );
});

boardRoutes.get("/:gid/boards/:bid/download", async (c) => {
  const auth = c.get("auth");
  const repo = c.get("repo");
  const store = c.get("store");
  const limits = c.get("limits");
  const gid = c.req.param("gid");
  const bid = c.req.param("bid");

  await requireGroupMember(repo, gid, auth.userId);
  const board = await repo.getBoard(gid, bid);
  if (!board) {
    throw new HttpError(404, "not_found", "Shared board not found");
  }

  const [owner, assetRefs, manifestUrl, thumbnailUrl, likedByMe] = await Promise.all([
    repo.getUser(board.ownerId),
    repo.getAssetRefs(board.assetHashes),
    store.presignGet(board.manifestKey, limits.presignTtlSeconds),
    board.thumbnailKey
      ? store.presignGet(board.thumbnailKey, limits.presignTtlSeconds)
      : Promise.resolve(null),
    repo.hasUserLikedBoard(board._id, auth.userId),
  ]);

  const assets = await Promise.all(
    board.assetHashes.map(async (hash) => {
      const ref = assetRefs.get(hash);
      const url = await store.presignGet(ref?.objectKey ?? `assets/${hash}`, limits.presignTtlSeconds);
      return {
        hash,
        mime: ref?.mime ?? "application/octet-stream",
        size: ref?.size ?? 0,
        url,
      };
    }),
  );

  return c.json({
    board: toSharedBoardDto(
      board,
      owner?.displayName ?? "Deleted User",
      owner?.avatarUrl ?? "",
      likedByMe,
      thumbnailUrl,
    ),
    manifestUrl,
    thumbnailUrl,
    expiresIn: limits.presignTtlSeconds,
    assets,
  });
});

boardRoutes.delete("/:gid/boards/:bid", async (c) => {
  const auth = c.get("auth");
  const repo = c.get("repo");
  const store = c.get("store");
  const gid = c.req.param("gid");
  const bid = c.req.param("bid");

  const { membership } = await requireGroupMember(repo, gid, auth.userId);
  const board = await repo.getBoard(gid, bid);
  if (!board) {
    throw new HttpError(404, "not_found", "Shared board not found");
  }

  const canDelete =
    board.ownerId === auth.userId ||
    membership.role === "owner" ||
    membership.role === "admin";
  if (!canDelete) {
    throw new HttpError(
      403,
      "forbidden",
      "Only the board owner, group admins, or the group owner can delete this board",
    );
  }

  const deleted = await repo.deleteBoard(gid, bid);
  if (!deleted) {
    throw new HttpError(404, "not_found", "Shared board not found");
  }
  await deleteObjectsBestEffort(store, deleted.keysToDelete);
  return c.body(null, 204);
});

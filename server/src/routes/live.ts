import { Hono } from "hono";
import { z } from "zod";
import { DEFAULT_DISPLAY_NAME } from "../auth";
import {
  ALLOWED_ASSET_MIMES,
  HttpError,
  INVITE_CODE_RE,
  MAX_ASSETS_PER_BOARD,
  SHA256_HEX_RE,
  type CloudErrorCode,
} from "../env";
import { enforceRateLimit, RATE_LIMIT_RULES } from "../rateLimit";
import {
  generateInviteCode,
  getClientIp,
  parseJsonBody,
  syncUserRoomsProfile,
  type AppBindings,
  type AppContext,
} from "../util";

export const liveRoutes = new Hono<AppBindings>();

const createRoomSchema = z.object({
  title: z.string().trim().min(1).max(120).optional(),
  styleB64: z.string().max(2048).optional(),
  readOnly: z.boolean().optional(),
  seeded: z.boolean().optional(),
});

const seedRoomSchema = z.object({
  title: z.string().trim().min(1).max(120).optional(),
  styleB64: z.string().max(2048).optional(),
  objects: z
    .array(
      z.object({
        id: z.string().min(1).max(64),
        cborB64: z.string().min(1).max(512 * 1024),
      }),
    )
    .max(20_000),
  assets: z
    .array(
      z.object({
        hash: z.string().regex(SHA256_HEX_RE),
        mime: z.string().refine((m) => ALLOWED_ASSET_MIMES.has(m), "Unsupported asset MIME type"),
        size: z.number().int().positive(),
      }),
    )
    .max(MAX_ASSETS_PER_BOARD)
    .optional(),
});

const assetRequestSchema = z.object({
  hash: z.string().regex(SHA256_HEX_RE),
  mime: z.string().refine((m) => ALLOWED_ASSET_MIMES.has(m), "Unsupported asset MIME type"),
  size: z.number().int().positive(),
});

function normalizeRoomCode(input: string): string {
  const cleaned = input.trim().toUpperCase();
  const compact = cleaned.replace(/-/g, "");
  const formatted =
    compact.length === 8 ? `${compact.slice(0, 4)}-${compact.slice(4, 8)}` : cleaned;
  if (!INVITE_CODE_RE.test(formatted)) {
    throw new HttpError(400, "invalid_data", "Invalid room code format");
  }
  return formatted;
}

function requireLiveBindings(c: AppContext) {
  const liveRooms = c.env.LIVE_ROOMS;
  const userRooms = c.env.USER_ROOMS;
  if (!liveRooms || !userRooms) {
    throw new HttpError(500, "server_error", "Live collaboration bindings are not configured");
  }
  return { liveRooms, userRooms };
}

async function forwardDoJson(res: Response): Promise<unknown> {
  const text = await res.text();
  let parsed: unknown = null;
  if (text.length > 0) {
    try {
      parsed = JSON.parse(text);
    } catch {
      parsed = null;
    }
  }
  if (!res.ok) {
    const errObj =
      parsed && typeof parsed === "object" && "error" in parsed
        ? (parsed as { error?: { code?: string; message?: string } }).error
        : undefined;
    const code = (errObj?.code ?? "server_error") as CloudErrorCode;
    const message = errObj?.message ?? `Live room request failed (${res.status})`;
    throw new HttpError(res.status, code, message);
  }
  return parsed;
}

// List current user's active hosted rooms
liveRoutes.get("/rooms", async (c) => {
  const auth = c.get("auth");
  const { userRooms } = requireLiveBindings(c);
  const stub = userRooms.get(userRooms.idFromName(auth.userId));
  const res = await stub.fetch("https://user-rooms.internal/rooms", { method: "GET" });
  const data = await forwardDoJson(res);
  return c.json(data);
});

// Create a new live room (defaults to readOnly: true)
liveRoutes.post("/rooms", async (c) => {
  const auth = c.get("auth");
  const limits = c.get("limits");
  const rateLimiter = c.get("rateLimiter");
  enforceRateLimit(rateLimiter, `live:create:u:${auth.userId}`, RATE_LIMIT_RULES.liveRoomCreateUser);

  const { liveRooms, userRooms } = requireLiveBindings(c);
  const body = await parseJsonBody(c, createRoomSchema);
  const title = body.title ?? "Live Room";
  const readOnly = body.readOnly ?? true;
  const seeded = body.seeded ?? false;

  interface CreatedRoomResult {
    code: string;
    hostUserId: string;
    title: string;
    readOnly: boolean;
    createdAt: number;
    expiresAt: number;
  }

  // Retry on extremely unlikely room code collision
  let code = "";
  let createdRoom: CreatedRoomResult | null = null;

  for (let attempt = 0; attempt < 4; attempt++) {
    code = generateInviteCode();
    const roomStub = liveRooms.get(liveRooms.idFromName(code));
    const initRes = await roomStub.fetch("https://live-room.internal/init", {
      method: "POST",
      headers: { "Content-Type": "application/json" },
      body: JSON.stringify({
        code,
        hostUserId: auth.userId,
        title,
        styleB64: body.styleB64,
        readOnly,
        seeded,
      }),
    });
    if (initRes.status === 409) continue;
    createdRoom = (await forwardDoJson(initRes)) as CreatedRoomResult;
    break;
  }

  if (!createdRoom) {
    throw new HttpError(500, "server_error", "Failed to allocate a unique room code");
  }

  // Register in UserRooms DO and enforce max active rooms per user
  const userStub = userRooms.get(userRooms.idFromName(auth.userId));
  const regRes = await userStub.fetch("https://user-rooms.internal/rooms", {
    method: "POST",
    headers: { "Content-Type": "application/json" },
    body: JSON.stringify({
      code: createdRoom.code,
      title: createdRoom.title,
      readOnly: createdRoom.readOnly,
      createdAt: createdRoom.createdAt,
      expiresAt: createdRoom.expiresAt,
      maxActiveRooms: limits.maxActiveRoomsPerUser,
    }),
  });

  if (!regRes.ok) {
    // Roll back the newly initialized room if user exceeded maxActiveRooms
    const roomStub = liveRooms.get(liveRooms.idFromName(createdRoom.code));
    await roomStub
      .fetch("https://live-room.internal/end", {
        method: "POST",
        headers: { "Content-Type": "application/json" },
        body: JSON.stringify({ userId: auth.userId }),
      })
      .catch(() => {});
    await forwardDoJson(regRes);
  }

  return c.json(createdRoom, 201);
});

// End a hosted room directly from LiveRoomDialog (without opening canvas)
liveRoutes.delete("/rooms/:code", async (c) => {
  const auth = c.get("auth");
  const code = normalizeRoomCode(c.req.param("code"));
  const { liveRooms } = requireLiveBindings(c);
  const roomStub = liveRooms.get(liveRooms.idFromName(code));
  const res = await roomStub.fetch("https://live-room.internal/end", {
    method: "POST",
    headers: { "Content-Type": "application/json" },
    body: JSON.stringify({ userId: auth.userId }),
  });
  const data = await forwardDoJson(res);
  return c.json(data);
});

// Seed initial objects/assets once when starting from an existing local board
liveRoutes.post("/rooms/:code/seed", async (c) => {
  const auth = c.get("auth");
  const code = normalizeRoomCode(c.req.param("code"));
  const { liveRooms } = requireLiveBindings(c);

  // Seed payload may be larger than MAX_JSON_BODY_BYTES (up to maxBoardBytes)
  const limits = c.get("limits");
  const rawText = await c.req.text();
  if (rawText.length > limits.maxBoardBytes) {
    throw new HttpError(413, "too_large", "Seed payload exceeds maximum board size");
  }
  let rawJson: unknown;
  try {
    rawJson = JSON.parse(rawText);
  } catch {
    throw new HttpError(400, "invalid_data", "Invalid JSON body");
  }
  const parsed = seedRoomSchema.safeParse(rawJson);
  if (!parsed.success) {
    const issue = parsed.error.issues[0];
    throw new HttpError(400, "invalid_data", issue?.message ?? "Invalid seed payload");
  }

  const roomStub = liveRooms.get(liveRooms.idFromName(code));
  const res = await roomStub.fetch("https://live-room.internal/seed", {
    method: "POST",
    headers: { "Content-Type": "application/json" },
    body: JSON.stringify({
      userId: auth.userId,
      ...parsed.data,
    }),
  });
  const data = await forwardDoJson(res);
  return c.json(data);
});

async function resolveLiveProfile(
  c: AppContext,
  userRooms: DurableObjectNamespace,
): Promise<{ displayName: string; avatarUrl: string }> {
  const auth = c.get("auth");
  try {
    const stub = userRooms.get(userRooms.idFromName(auth.userId));
    const res = await stub.fetch("https://user-rooms.internal/profile", {
      method: "GET",
    });
    if (res.ok) {
      const cached = (await res.json()) as {
        displayName?: string | null;
        avatarUrl?: string | null;
      };
      if (
        typeof cached.displayName === "string" &&
        cached.displayName.trim().length > 0 &&
        cached.displayName.trim() !== DEFAULT_DISPLAY_NAME
      ) {
        return {
          displayName: cached.displayName.trim().slice(0, 80),
          avatarUrl: cached.avatarUrl || auth.avatarUrl,
        };
      }
    }
  } catch {
    // Best-effort cache lookup; fall through.
  }

  if (auth.displayName !== DEFAULT_DISPLAY_NAME) {
    await syncUserRoomsProfile(c.env, auth.userId, auth.displayName, auth.avatarUrl);
    return { displayName: auth.displayName, avatarUrl: auth.avatarUrl };
  }

  let displayName = DEFAULT_DISPLAY_NAME;
  let avatarUrl = auth.avatarUrl;

  try {
    const repo = await c.get("getRepo")();
    const user = await repo.getUser(auth.userId);
    if (user) {
      if (user.displayName && user.displayName.trim().length > 0) {
        displayName = user.displayName.trim().slice(0, 80);
      }
      if (user.avatarUrl) {
        avatarUrl = user.avatarUrl;
      }
    }
  } catch {
    // Fall through to Clerk userinfo fallback.
  }

  if (displayName === DEFAULT_DISPLAY_NAME) {
    const userInfo = await c.get("fetchUserInfo")(c.get("accessToken"), c.env);
    if (userInfo?.displayName) {
      displayName = userInfo.displayName;
    }
    if (!avatarUrl && userInfo?.avatarUrl) {
      avatarUrl = userInfo.avatarUrl;
    }
  }

  if (displayName !== DEFAULT_DISPLAY_NAME) {
    await syncUserRoomsProfile(c.env, auth.userId, displayName, avatarUrl);
  }

  return { displayName, avatarUrl };
}

// WebSocket upgrade into LiveRoom DO
liveRoutes.get("/rooms/:code/ws", async (c) => {
  const auth = c.get("auth");
  const rateLimiter = c.get("rateLimiter");
  const ip = getClientIp(c);
  enforceRateLimit(rateLimiter, `live:join:u:${auth.userId}`, RATE_LIMIT_RULES.liveRoomJoinUser);
  enforceRateLimit(rateLimiter, `live:join:ip:${ip}`, RATE_LIMIT_RULES.liveRoomJoinIp);

  const code = normalizeRoomCode(c.req.param("code"));
  const { liveRooms, userRooms } = requireLiveBindings(c);
  const profile = await resolveLiveProfile(c, userRooms);
  const roomStub = liveRooms.get(liveRooms.idFromName(code));

  const targetUrl = new URL("https://live-room.internal/ws");
  const sinceSeq = c.req.query("sinceSeq");
  if (sinceSeq !== undefined) {
    targetUrl.searchParams.set("sinceSeq", sinceSeq);
  }

  const headers = new Headers();
  const upgrade = c.req.header("upgrade");
  if (upgrade) headers.set("Upgrade", upgrade);
  headers.set("x-wb-user-id", auth.userId);
  headers.set("x-wb-display-name", profile.displayName);
  headers.set("x-wb-avatar-url", profile.avatarUrl);

  return roomStub.fetch(targetUrl.toString(), {
    method: "GET",
    headers,
  });
});

// Request presigned PUT URL for a room asset
liveRoutes.post("/rooms/:code/assets/prepare", async (c) => {
  const auth = c.get("auth");
  const rateLimiter = c.get("rateLimiter");
  enforceRateLimit(
    rateLimiter,
    `live:asset:u:${auth.userId}`,
    RATE_LIMIT_RULES.liveAssetPrepareUser,
  );

  const code = normalizeRoomCode(c.req.param("code"));
  const { liveRooms } = requireLiveBindings(c);
  const body = await parseJsonBody(c, assetRequestSchema);
  const roomStub = liveRooms.get(liveRooms.idFromName(code));
  const res = await roomStub.fetch("https://live-room.internal/assets/prepare", {
    method: "POST",
    headers: { "Content-Type": "application/json" },
    body: JSON.stringify({ userId: auth.userId, ...body }),
  });
  const data = await forwardDoJson(res);
  return c.json(data);
});

// Commit an uploaded room asset (verifies object exists in B2 and records in DO SQLite)
liveRoutes.post("/rooms/:code/assets/commit", async (c) => {
  const auth = c.get("auth");
  const code = normalizeRoomCode(c.req.param("code"));
  const { liveRooms } = requireLiveBindings(c);
  const body = await parseJsonBody(c, assetRequestSchema);
  const roomStub = liveRooms.get(liveRooms.idFromName(code));
  const res = await roomStub.fetch("https://live-room.internal/assets/commit", {
    method: "POST",
    headers: { "Content-Type": "application/json" },
    body: JSON.stringify({ userId: auth.userId, ...body }),
  });
  const data = await forwardDoJson(res);
  return c.json(data);
});

// Get presigned GET URL for a room asset (active room + 10-min grace window)
liveRoutes.get("/rooms/:code/assets/:hash", async (c) => {
  const auth = c.get("auth");
  const code = normalizeRoomCode(c.req.param("code"));
  const hash = c.req.param("hash").toLowerCase();
  if (!SHA256_HEX_RE.test(hash)) {
    throw new HttpError(400, "invalid_data", "Invalid asset hash");
  }
  const { liveRooms } = requireLiveBindings(c);
  const roomStub = liveRooms.get(liveRooms.idFromName(code));
  const res = await roomStub.fetch(`https://live-room.internal/assets/${hash}`, {
    method: "GET",
    headers: { "x-wb-user-id": auth.userId },
  });
  const data = await forwardDoJson(res);
  return c.json(data);
});

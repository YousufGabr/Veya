import { Hono } from "hono";
import { HttpError } from "../env";
import { enforceRateLimit, RATE_LIMIT_RULES } from "../rateLimit";
import {
  decodeLikeCursor,
  encodeLikeCursor,
  requireGroupMember,
  type AppBindings,
} from "../util";

export const likeRoutes = new Hono<AppBindings>();

likeRoutes.put("/:gid/boards/:bid/like", async (c) => {
  const auth = c.get("auth");
  const repo = c.get("repo");
  const rateLimiter = c.get("rateLimiter");
  const gid = c.req.param("gid");
  const bid = c.req.param("bid");

  enforceRateLimit(
    rateLimiter,
    `boards:like:user:${auth.userId}`,
    RATE_LIMIT_RULES.boardLikeUser,
  );

  await requireGroupMember(repo, gid, auth.userId);
  const now = Date.now();
  await repo.upsertUserFromClaims(auth, now);

  const result = await repo.likeBoard(gid, bid, auth.userId, now);
  if (!result) {
    throw new HttpError(404, "not_found", "Shared board not found");
  }
  return c.json(result);
});

likeRoutes.delete("/:gid/boards/:bid/like", async (c) => {
  const auth = c.get("auth");
  const repo = c.get("repo");
  const rateLimiter = c.get("rateLimiter");
  const gid = c.req.param("gid");
  const bid = c.req.param("bid");

  enforceRateLimit(
    rateLimiter,
    `boards:like:user:${auth.userId}`,
    RATE_LIMIT_RULES.boardLikeUser,
  );

  await requireGroupMember(repo, gid, auth.userId);
  const result = await repo.unlikeBoard(gid, bid, auth.userId);
  if (!result) {
    throw new HttpError(404, "not_found", "Shared board not found");
  }
  return c.json(result);
});

likeRoutes.get("/:gid/boards/:bid/likes", async (c) => {
  const auth = c.get("auth");
  const repo = c.get("repo");
  const gid = c.req.param("gid");
  const bid = c.req.param("bid");

  await requireGroupMember(repo, gid, auth.userId);
  const board = await repo.getBoard(gid, bid);
  if (!board) {
    throw new HttpError(404, "not_found", "Shared board not found");
  }

  const rawLimit = c.req.query("limit");
  let limit = 50;
  if (rawLimit !== undefined) {
    if (!/^\d+$/.test(rawLimit.trim())) {
      throw new HttpError(400, "invalid_data", "Invalid limit parameter");
    }
    const parsed = Number.parseInt(rawLimit.trim(), 10);
    if (parsed < 1 || parsed > 100) {
      throw new HttpError(400, "invalid_data", "limit must be between 1 and 100");
    }
    limit = parsed;
  }

  const cursor = decodeLikeCursor(c.req.query("cursor"));
  const { items, nextCursor } = await repo.listLikers(gid, bid, limit, cursor);

  return c.json({
    likers: items.map((item) => ({
      userId: item.userId,
      displayName: item.displayName,
      avatarUrl: item.avatarUrl,
      likedAt: item.likedAt,
    })),
    nextCursor: nextCursor ? encodeLikeCursor(nextCursor) : null,
  });
});

import { Hono } from "hono";
import { z } from "zod";
import { isDuplicateKeyError } from "../db";
import { HttpError } from "../env";
import { enforceRateLimit, RATE_LIMIT_RULES } from "../rateLimit";
import {
  generateInviteCode,
  getClientIp,
  normalizeInviteCode,
  parseJsonBody,
  requireGroupMember,
  requireRole,
  toGroupDto,
  toInviteDto,
  type AppBindings,
} from "../util";

const createInviteSchema = z.object({
  expiresInHours: z.number().int().min(1).max(720).optional().default(168),
  maxUses: z.number().int().min(0).max(1000).optional().default(0),
});

export const groupInviteRoutes = new Hono<AppBindings>();
export const inviteJoinRoutes = new Hono<AppBindings>();

groupInviteRoutes.get("/:gid/invites", async (c) => {
  const auth = c.get("auth");
  const repo = c.get("repo");
  const gid = c.req.param("gid");

  const { membership } = await requireGroupMember(repo, gid, auth.userId);
  requireRole(membership, ["owner", "admin"], "Only owners or admins can list invites");

  const invites = await repo.listInvites(gid, Date.now());
  return c.json({ invites: invites.map(toInviteDto) });
});

groupInviteRoutes.post("/:gid/invites", async (c) => {
  const auth = c.get("auth");
  const repo = c.get("repo");
  const gid = c.req.param("gid");

  const { membership } = await requireGroupMember(repo, gid, auth.userId);
  requireRole(membership, ["owner", "admin"], "Only owners or admins can create invites");

  const body = await parseJsonBody(c, createInviteSchema);
  const now = Date.now();
  const expiresAt = now + body.expiresInHours * 3600 * 1000;

  let lastErr: unknown;
  for (let attempt = 0; attempt < 5; attempt++) {
    const code = generateInviteCode();
    try {
      const invite = await repo.createInvite({
        _id: code,
        groupId: gid,
        createdBy: auth.userId,
        expiresAt,
        maxUses: body.maxUses,
        usedCount: 0,
        revoked: false,
        createdAt: now,
      });
      return c.json({ invite: toInviteDto(invite) }, 201);
    } catch (err) {
      if (isDuplicateKeyError(err)) {
        lastErr = err;
        continue;
      }
      throw err;
    }
  }
  throw lastErr ?? new HttpError(500, "server_error", "Failed to generate unique invite code");
});

groupInviteRoutes.delete("/:gid/invites/:code", async (c) => {
  const auth = c.get("auth");
  const repo = c.get("repo");
  const gid = c.req.param("gid");
  const code = normalizeInviteCode(c.req.param("code"));

  const { membership } = await requireGroupMember(repo, gid, auth.userId);
  requireRole(membership, ["owner", "admin"], "Only owners or admins can revoke invites");

  const revoked = await repo.revokeInvite(gid, code);
  if (!revoked) {
    throw new HttpError(404, "not_found", "Invite not found");
  }
  return c.body(null, 204);
});

inviteJoinRoutes.post("/:code/join", async (c) => {
  const auth = c.get("auth");
  const repo = c.get("repo");
  const limits = c.get("limits");
  const rateLimiter = c.get("rateLimiter");

  enforceRateLimit(
    rateLimiter,
    `invite:join:user:${auth.userId}`,
    RATE_LIMIT_RULES.inviteJoinUser,
  );
  enforceRateLimit(
    rateLimiter,
    `invite:join:ip:${getClientIp(c)}`,
    RATE_LIMIT_RULES.inviteJoinIp,
  );

  const code = normalizeInviteCode(c.req.param("code"));
  const now = Date.now();
  await repo.upsertUserFromClaims(auth, now);

  const result = await repo.joinByInvite(code, auth.userId, limits.maxMembersPerGroup, now);
  switch (result.status) {
    case "joined":
      return c.json({
        group: toGroupDto(result.group, result.role),
        alreadyMember: false,
      });
    case "already_member":
      return c.json({
        group: toGroupDto(result.group, result.role),
        alreadyMember: true,
      });
    case "not_found":
      throw new HttpError(404, "not_found", "Invite code not found");
    case "revoked":
      throw new HttpError(409, "conflict", "Invite code has been revoked");
    case "expired":
      throw new HttpError(409, "conflict", "Invite code has expired");
    case "max_uses_reached":
      throw new HttpError(409, "conflict", "Invite code has reached its maximum uses");
    case "group_full":
      throw new HttpError(
        409,
        "quota_exceeded",
        `Group has reached the maximum of ${limits.maxMembersPerGroup} members`,
      );
  }
});

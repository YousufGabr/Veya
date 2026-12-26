import { Hono } from "hono";
import { z } from "zod";
import { HttpError } from "../env";
import { deleteObjectsBestEffort } from "../storage";
import {
  generateId,
  parseJsonBody,
  requireGroupMember,
  requireRole,
  toGroupDto,
  toMemberDto,
  type AppBindings,
} from "../util";

const groupNameSchema = z.object({
  name: z.string().trim().min(1).max(80),
});

const updateMemberRoleSchema = z.object({
  role: z.enum(["admin", "member"]),
});

export const groupRoutes = new Hono<AppBindings>();

groupRoutes.get("/", async (c) => {
  const auth = c.get("auth");
  const repo = c.get("repo");

  const items = await repo.listGroupsForUser(auth.userId);
  return c.json({
    groups: items.map(({ group, role }) => toGroupDto(group, role)),
  });
});

groupRoutes.post("/", async (c) => {
  const auth = c.get("auth");
  const repo = c.get("repo");
  const limits = c.get("limits");

  const body = await parseJsonBody(c, groupNameSchema);
  const now = Date.now();
  await repo.upsertUserFromClaims(auth, now);

  const groupId = generateId("grp");
  const group = await repo.createGroup(
    {
      _id: groupId,
      name: body.name,
      ownerId: auth.userId,
      memberCount: 1,
      boardCount: 0,
      createdAt: now,
      updatedAt: now,
    },
    {
      _id: `${groupId}_${auth.userId}`,
      groupId,
      userId: auth.userId,
      role: "owner",
      joinedAt: now,
    },
    limits.maxGroupsPerUser,
  );

  return c.json({ group: toGroupDto(group, "owner") }, 201);
});

groupRoutes.get("/:gid", async (c) => {
  const auth = c.get("auth");
  const repo = c.get("repo");
  const gid = c.req.param("gid");

  const { group, membership } = await requireGroupMember(repo, gid, auth.userId);
  return c.json({ group: toGroupDto(group, membership.role) });
});

groupRoutes.patch("/:gid", async (c) => {
  const auth = c.get("auth");
  const repo = c.get("repo");
  const gid = c.req.param("gid");

  const { membership } = await requireGroupMember(repo, gid, auth.userId);
  requireRole(membership, ["owner", "admin"], "Only owners or admins can rename a group");

  const body = await parseJsonBody(c, groupNameSchema);
  const updated = await repo.renameGroup(gid, body.name, Date.now());
  if (!updated) {
    throw new HttpError(404, "not_found", "Group not found");
  }
  return c.json({ group: toGroupDto(updated, membership.role) });
});

groupRoutes.delete("/:gid", async (c) => {
  const auth = c.get("auth");
  const repo = c.get("repo");
  const store = c.get("store");
  const gid = c.req.param("gid");

  const { membership } = await requireGroupMember(repo, gid, auth.userId);
  requireRole(membership, ["owner"], "Only the group owner can delete a group");

  const { keysToDelete } = await repo.deleteGroup(gid);
  await deleteObjectsBestEffort(store, keysToDelete);
  return c.body(null, 204);
});

groupRoutes.get("/:gid/members", async (c) => {
  const auth = c.get("auth");
  const repo = c.get("repo");
  const gid = c.req.param("gid");

  await requireGroupMember(repo, gid, auth.userId);
  const members = await repo.listMembers(gid);
  return c.json({ members: members.map(toMemberDto) });
});

groupRoutes.patch("/:gid/members/:uid", async (c) => {
  const auth = c.get("auth");
  const repo = c.get("repo");
  const gid = c.req.param("gid");
  const targetUid = c.req.param("uid");

  const { membership } = await requireGroupMember(repo, gid, auth.userId);
  requireRole(membership, ["owner"], "Only the group owner can change member roles");

  if (targetUid === auth.userId) {
    throw new HttpError(409, "conflict", "Group owner cannot change their own role");
  }

  const body = await parseJsonBody(c, updateMemberRoleSchema);
  const targetMembership = await repo.getMembership(gid, targetUid);
  if (!targetMembership) {
    throw new HttpError(404, "not_found", "Member not found");
  }
  if (targetMembership.role === "owner") {
    throw new HttpError(409, "conflict", "Cannot change the group owner's role");
  }

  const updated = await repo.setMemberRole(gid, targetUid, body.role);
  if (!updated) {
    throw new HttpError(404, "not_found", "Member not found");
  }

  const user = await repo.getUser(targetUid);
  return c.json({
    member: toMemberDto({
      userId: updated.userId,
      displayName: user?.displayName ?? "Deleted User",
      avatarUrl: user?.avatarUrl ?? "",
      role: updated.role,
      joinedAt: updated.joinedAt,
    }),
  });
});

groupRoutes.delete("/:gid/members/:uid", async (c) => {
  const auth = c.get("auth");
  const repo = c.get("repo");
  const gid = c.req.param("gid");
  const targetUid = c.req.param("uid");

  const { membership } = await requireGroupMember(repo, gid, auth.userId);
  requireRole(membership, ["owner", "admin"], "Only owners or admins can remove members");

  if (targetUid === auth.userId) {
    throw new HttpError(409, "conflict", "Use POST /leave to leave a group");
  }

  const targetMembership = await repo.getMembership(gid, targetUid);
  if (!targetMembership) {
    throw new HttpError(404, "not_found", "Member not found");
  }

  if (targetMembership.role === "owner") {
    throw new HttpError(403, "forbidden", "Cannot remove the group owner");
  }
  if (membership.role === "admin" && targetMembership.role === "admin") {
    throw new HttpError(403, "forbidden", "Admins cannot remove other admins");
  }

  const removed = await repo.removeMemberAndLikes(gid, targetUid);
  if (!removed) {
    throw new HttpError(404, "not_found", "Member not found");
  }
  return c.body(null, 204);
});

groupRoutes.post("/:gid/leave", async (c) => {
  const auth = c.get("auth");
  const repo = c.get("repo");
  const gid = c.req.param("gid");

  const { membership } = await requireGroupMember(repo, gid, auth.userId);
  if (membership.role === "owner") {
    throw new HttpError(
      409,
      "conflict",
      "Group owner cannot leave. Delete the group instead.",
    );
  }

  await repo.removeMemberAndLikes(gid, auth.userId);
  return c.body(null, 204);
});

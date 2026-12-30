import { Hono } from "hono";
import { z } from "zod";
import { DEFAULT_DISPLAY_NAME } from "../auth";
import { HttpError } from "../env";
import { deleteObjectsBestEffort } from "../storage";
import {
  clearUserRoomsProfile,
  parseJsonBody,
  syncUserRoomsProfile,
  toUserDto,
  type AppBindings,
} from "../util";

const updateProfileSchema = z.object({
  displayName: z.string().trim().min(1).max(80),
});

export const accountRoutes = new Hono<AppBindings>();

accountRoutes.get("/me", async (c) => {
  const auth = c.get("auth");
  const repo = c.get("repo");
  const limits = c.get("limits");

  let claims = auth;
  if (claims.displayName === DEFAULT_DISPLAY_NAME || !claims.email) {
    const existing = await repo.getUser(claims.userId);
    const needsHydration =
      !existing ||
      existing.displayName === DEFAULT_DISPLAY_NAME ||
      !existing.email;
    if (needsHydration) {
      const userInfo = await c.get("fetchUserInfo")(c.get("accessToken"), c.env);
      if (userInfo) {
        claims = {
          ...claims,
          displayName:
            claims.displayName !== DEFAULT_DISPLAY_NAME
              ? claims.displayName
              : (userInfo.displayName ?? claims.displayName),
          email: claims.email || userInfo.email || "",
          avatarUrl: claims.avatarUrl || userInfo.avatarUrl || "",
        };
      }
    }
  }

  const user = await repo.upsertUserFromClaims(claims, Date.now());
  await syncUserRoomsProfile(c.env, user._id, user.displayName, user.avatarUrl);
  return c.json({ user: toUserDto(user, limits) });
});

accountRoutes.patch("/me", async (c) => {
  const auth = c.get("auth");
  const repo = c.get("repo");
  const limits = c.get("limits");

  const body = await parseJsonBody(c, updateProfileSchema);
  const now = Date.now();
  await repo.upsertUserFromClaims(auth, now);
  const updated = await repo.updateUserDisplayName(auth.userId, body.displayName, now);
  if (!updated) {
    throw new HttpError(404, "not_found", "User not found");
  }
  await syncUserRoomsProfile(c.env, updated._id, updated.displayName, updated.avatarUrl);
  return c.json({ user: toUserDto(updated, limits) });
});

accountRoutes.delete("/me", async (c) => {
  const auth = c.get("auth");
  const repo = c.get("repo");
  const store = c.get("store");

  const { keysToDelete } = await repo.deleteAccount(auth.userId);
  await clearUserRoomsProfile(c.env, auth.userId);
  await deleteObjectsBestEffort(store, keysToDelete);
  return c.body(null, 204);
});

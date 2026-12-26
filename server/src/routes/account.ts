import { Hono } from "hono";
import { z } from "zod";
import { HttpError } from "../env";
import { deleteObjectsBestEffort } from "../storage";
import { parseJsonBody, toUserDto, type AppBindings } from "../util";

const updateProfileSchema = z.object({
  displayName: z.string().trim().min(1).max(80),
});

export const accountRoutes = new Hono<AppBindings>();

accountRoutes.get("/me", async (c) => {
  const auth = c.get("auth");
  const repo = c.get("repo");
  const limits = c.get("limits");

  const user = await repo.upsertUserFromClaims(auth, Date.now());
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
  return c.json({ user: toUserDto(updated, limits) });
});

accountRoutes.delete("/me", async (c) => {
  const auth = c.get("auth");
  const repo = c.get("repo");
  const store = c.get("store");

  const { keysToDelete } = await repo.deleteAccount(auth.userId);
  await deleteObjectsBestEffort(store, keysToDelete);
  return c.body(null, 204);
});

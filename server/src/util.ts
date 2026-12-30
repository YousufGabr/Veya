import type { Context } from "hono";
import type { z } from "zod";
import type { AuthClaims, UserInfoFetcher } from "./auth";
import type {
  CloudRepo,
  GroupDoc,
  GroupMemberDoc,
  GroupRole,
  InviteDoc,
  LikeCursor,
  MemberWithProfile,
  SharedBoardDoc,
  UserDoc,
} from "./db";
import {
  HttpError,
  INVITE_CODE_RE,
  MAX_JSON_BODY_BYTES,
  type Env,
  type ServerLimits,
} from "./env";
import type { RateLimiter } from "./rateLimit";
import type { ObjectStore } from "./storage";

export interface AppBindings {
  Bindings: Env;
  Variables: {
    auth: AuthClaims;
    accessToken: string;
    repo: CloudRepo;
    getRepo: () => Promise<CloudRepo>;
    fetchUserInfo: UserInfoFetcher;
    store: ObjectStore;
    limits: ServerLimits;
    rateLimiter: RateLimiter;
  };
}

export async function syncUserRoomsProfile(
  env: Env,
  userId: string,
  displayName: string,
  avatarUrl: string,
): Promise<void> {
  if (!env.USER_ROOMS || !userId || !displayName.trim()) return;
  try {
    const stub = env.USER_ROOMS.get(env.USER_ROOMS.idFromName(userId));
    await stub.fetch("https://user-rooms.internal/profile", {
      method: "PUT",
      headers: { "Content-Type": "application/json" },
      body: JSON.stringify({
        displayName: displayName.trim().slice(0, 80),
        avatarUrl: avatarUrl.trim().slice(0, 2048),
      }),
    });
  } catch {
    // Best-effort profile cache sync.
  }
}

export async function clearUserRoomsProfile(env: Env, userId: string): Promise<void> {
  if (!env.USER_ROOMS || !userId) return;
  try {
    const stub = env.USER_ROOMS.get(env.USER_ROOMS.idFromName(userId));
    await stub.fetch("https://user-rooms.internal/profile", {
      method: "DELETE",
    });
  } catch {
    // Best-effort profile cache clear.
  }
}

export type AppContext = Context<AppBindings>;

const INVITE_ALPHABET = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789"; // 32 chars (exact power of 2, no 0/O/1/I)

export function generateId(prefix: string): string {
  const bytes = new Uint8Array(12);
  crypto.getRandomValues(bytes);
  let hex = "";
  for (const b of bytes) {
    hex += b.toString(16).padStart(2, "0");
  }
  return `${prefix}_${hex}`;
}

export function generateInviteCode(): string {
  const bytes = new Uint8Array(8);
  crypto.getRandomValues(bytes);
  let raw = "";
  for (const b of bytes) {
    raw += INVITE_ALPHABET[b & 31]!;
  }
  return `${raw.slice(0, 4)}-${raw.slice(4, 8)}`;
}

export function normalizeInviteCode(input: string): string {
  const cleaned = input.trim().toUpperCase();
  const compact = cleaned.replace(/-/g, "");
  const formatted =
    compact.length === 8 ? `${compact.slice(0, 4)}-${compact.slice(4, 8)}` : cleaned;
  if (!INVITE_CODE_RE.test(formatted)) {
    throw new HttpError(400, "invalid_data", "Invalid invite code format");
  }
  return formatted;
}

export async function parseJsonBody<T extends z.ZodTypeAny>(
  c: AppContext,
  schema: T,
): Promise<z.infer<T>> {
  const contentLengthHeader = c.req.header("content-length");
  if (contentLengthHeader) {
    const len = Number.parseInt(contentLengthHeader, 10);
    if (Number.isFinite(len) && len > MAX_JSON_BODY_BYTES) {
      throw new HttpError(413, "too_large", "Request body exceeds maximum size");
    }
  }

  let rawText: string;
  try {
    rawText = await c.req.text();
  } catch {
    throw new HttpError(400, "invalid_data", "Failed to read request body");
  }

  if (rawText.length > MAX_JSON_BODY_BYTES) {
    throw new HttpError(413, "too_large", "Request body exceeds maximum size");
  }

  let parsed: unknown;
  try {
    parsed = JSON.parse(rawText);
  } catch {
    throw new HttpError(400, "invalid_data", "Invalid JSON body");
  }

  const result = schema.safeParse(parsed);
  if (!result.success) {
    const firstIssue = result.error.issues[0];
    const path = firstIssue?.path.join(".");
    const detail = firstIssue ? (path ? `${path}: ${firstIssue.message}` : firstIssue.message) : "Invalid request payload";
    throw new HttpError(400, "invalid_data", detail);
  }
  return result.data;
}

export async function requireGroupMember(
  repo: CloudRepo,
  groupId: string,
  userId: string,
): Promise<{ group: GroupDoc; membership: GroupMemberDoc }> {
  const [group, membership] = await Promise.all([
    repo.getGroup(groupId),
    repo.getMembership(groupId, userId),
  ]);
  if (!group) {
    throw new HttpError(404, "not_found", "Group not found");
  }
  if (!membership) {
    throw new HttpError(403, "forbidden", "You are not a member of this group");
  }
  return { group, membership };
}

export function requireRole(
  membership: GroupMemberDoc,
  allowed: GroupRole[],
  message = "Insufficient group permissions",
): void {
  if (!allowed.includes(membership.role)) {
    throw new HttpError(403, "forbidden", message);
  }
}

export function toUserDto(user: UserDoc, limits: ServerLimits) {
  return {
    id: user._id,
    displayName: user.displayName,
    email: user.email,
    avatarUrl: user.avatarUrl,
    storageUsedBytes: user.storageUsedBytes,
    storageLimitBytes: limits.maxUserStorageBytes,
    maxBoardBytes: limits.maxBoardBytes,
    maxAssetBytes: limits.maxAssetBytes,
    maxGroupsPerUser: limits.maxGroupsPerUser,
    maxMembersPerGroup: limits.maxMembersPerGroup,
    maxBoardsPerGroup: limits.maxBoardsPerGroup,
    createdAt: user.createdAt,
    updatedAt: user.updatedAt,
  };
}

export function toGroupDto(group: GroupDoc, myRole: GroupRole) {
  return {
    id: group._id,
    name: group.name,
    ownerId: group.ownerId,
    myRole,
    memberCount: group.memberCount,
    boardCount: group.boardCount,
    createdAt: group.createdAt,
    updatedAt: group.updatedAt,
  };
}

export function toMemberDto(member: MemberWithProfile) {
  return {
    userId: member.userId,
    displayName: member.displayName,
    avatarUrl: member.avatarUrl,
    role: member.role,
    joinedAt: member.joinedAt,
  };
}

export function toInviteDto(invite: InviteDoc) {
  return {
    code: invite._id,
    groupId: invite.groupId,
    joinUrl: `whiteboard://join/${invite._id}`,
    createdBy: invite.createdBy,
    expiresAt: invite.expiresAt,
    maxUses: invite.maxUses,
    usedCount: invite.usedCount,
    revoked: invite.revoked,
    createdAt: invite.createdAt,
  };
}

export function toSharedBoardDto(
  board: SharedBoardDoc,
  ownerName: string,
  ownerAvatarUrl: string,
  likedByMe: boolean,
  thumbnailUrl: string | null,
) {
  return {
    id: board._id,
    groupId: board.groupId,
    ownerId: board.ownerId,
    ownerName,
    ownerAvatarUrl,
    sourceBoardId: board.sourceBoardId,
    title: board.title,
    version: board.version,
    sizeBytes: board.sizeBytes,
    assetBytesTotal: board.assetBytesTotal,
    likeCount: board.likeCount,
    likedByMe,
    thumbnailUrl,
    createdAt: board.createdAt,
    updatedAt: board.updatedAt,
  };
}

export function encodeLikeCursor(cursor: LikeCursor): string {
  const raw = JSON.stringify({ t: cursor.createdAt, id: cursor.id });
  const bytes = new TextEncoder().encode(raw);
  let binary = "";
  for (const b of bytes) binary += String.fromCharCode(b);
  return btoa(binary).replace(/\+/g, "-").replace(/\//g, "_").replace(/=+$/, "");
}

export function decodeLikeCursor(token: string | undefined): LikeCursor | null {
  if (!token) return null;
  try {
    const padded = token.replace(/-/g, "+").replace(/_/g, "/");
    const padLen = (4 - (padded.length % 4)) % 4;
    const binary = atob(padded + "=".repeat(padLen));
    const bytes = new Uint8Array(binary.length);
    for (let i = 0; i < binary.length; i++) {
      bytes[i] = binary.charCodeAt(i);
    }
    const parsed: unknown = JSON.parse(new TextDecoder().decode(bytes));
    if (
      typeof parsed === "object" &&
      parsed !== null &&
      "t" in parsed &&
      "id" in parsed &&
      typeof (parsed as { t: unknown }).t === "number" &&
      Number.isFinite((parsed as { t: number }).t) &&
      typeof (parsed as { id: unknown }).id === "string" &&
      (parsed as { id: string }).id.length > 0
    ) {
      return {
        createdAt: (parsed as { t: number }).t,
        id: (parsed as { id: string }).id,
      };
    }
  } catch {
    // Fall through to throw
  }
  throw new HttpError(400, "invalid_data", "Invalid pagination cursor");
}

export function getClientIp(c: AppContext): string {
  const cfIp = c.req.header("cf-connecting-ip");
  if (cfIp) return cfIp.trim();
  const forwarded = c.req.header("x-forwarded-for");
  if (forwarded) return forwarded.split(",")[0]?.trim() || "unknown";
  return "unknown";
}

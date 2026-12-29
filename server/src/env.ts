export interface Env {
  // Public vars (wrangler.toml [vars])
  CLERK_ISSUER: string;
  CLERK_AUDIENCE?: string;
  S3_ENDPOINT: string;
  S3_REGION: string;
  S3_BUCKET: string;
  MONGODB_DB: string;
  MAX_BOARD_BYTES: string;
  MAX_ASSET_BYTES: string;
  MAX_USER_STORAGE_BYTES: string;
  MAX_MEMBERS_PER_GROUP: string;
  MAX_GROUPS_PER_USER: string;
  MAX_BOARDS_PER_GROUP: string;
  PRESIGN_TTL_SECONDS: string;
  MAX_ROOM_PEERS?: string;
  MAX_ACTIVE_ROOMS_PER_USER?: string;
  ROOM_IDLE_TTL_MS?: string;
  ROOM_EMPTY_IDLE_TTL_MS?: string;
  ROOM_ASSET_GRACE_MS?: string;
  MAX_WS_MSG_BYTES?: string;

  // Durable Objects (Live Rooms)
  LIVE_ROOMS?: DurableObjectNamespace;
  USER_ROOMS?: DurableObjectNamespace;

  // Secrets (wrangler secret put / .dev.vars)
  MONGODB_URI: string;
  S3_ACCESS_KEY_ID: string;
  S3_SECRET_ACCESS_KEY: string;
}

export interface ServerLimits {
  maxBoardBytes: number;
  maxAssetBytes: number;
  maxThumbnailBytes: number;
  maxUserStorageBytes: number;
  maxMembersPerGroup: number;
  maxGroupsPerUser: number;
  maxBoardsPerGroup: number;
  presignTtlSeconds: number;
  maxRoomPeers: number;
  maxActiveRoomsPerUser: number;
  roomIdleTtlMs: number;
  roomEmptyIdleTtlMs: number;
  roomAssetGraceMs: number;
  maxWsMsgBytes: number;
}

function parsePositiveInt(raw: string | undefined, fallback: number): number {
  if (!raw) return fallback;
  const trimmed = raw.trim();
  if (!/^\d+$/.test(trimmed)) return fallback;
  const parsed = Number.parseInt(trimmed, 10);
  return Number.isSafeInteger(parsed) && parsed > 0 ? parsed : fallback;
}

export function getLimits(env: Partial<Env>): ServerLimits {
  const maxAssetBytes = parsePositiveInt(env.MAX_ASSET_BYTES, 15 * 1024 * 1024);
  return {
    maxBoardBytes: parsePositiveInt(env.MAX_BOARD_BYTES, 25 * 1024 * 1024),
    maxAssetBytes,
    maxThumbnailBytes: Math.min(maxAssetBytes, 5 * 1024 * 1024),
    maxUserStorageBytes: parsePositiveInt(env.MAX_USER_STORAGE_BYTES, 500 * 1024 * 1024),
    maxMembersPerGroup: parsePositiveInt(env.MAX_MEMBERS_PER_GROUP, 100),
    maxGroupsPerUser: parsePositiveInt(env.MAX_GROUPS_PER_USER, 50),
    maxBoardsPerGroup: parsePositiveInt(env.MAX_BOARDS_PER_GROUP, 200),
    presignTtlSeconds: parsePositiveInt(env.PRESIGN_TTL_SECONDS, 600),
    maxRoomPeers: parsePositiveInt(env.MAX_ROOM_PEERS, 20),
    maxActiveRoomsPerUser: parsePositiveInt(env.MAX_ACTIVE_ROOMS_PER_USER, 3),
    roomIdleTtlMs: parsePositiveInt(env.ROOM_IDLE_TTL_MS, 24 * 60 * 60 * 1000),
    roomEmptyIdleTtlMs: parsePositiveInt(env.ROOM_EMPTY_IDLE_TTL_MS, 6 * 60 * 60 * 1000),
    roomAssetGraceMs: parsePositiveInt(env.ROOM_ASSET_GRACE_MS, 10 * 60 * 1000),
    maxWsMsgBytes: parsePositiveInt(env.MAX_WS_MSG_BYTES, 512 * 1024),
  };
}

/**
 * Error codes matching the desktop client's CloudErrorCode enum in src/contracts/Cloud.h.
 */
export type CloudErrorCode =
  | "unauthorized"
  | "forbidden"
  | "not_found"
  | "conflict"
  | "quota_exceeded"
  | "too_large"
  | "invalid_data"
  | "rate_limited"
  | "server_error";

export class HttpError extends Error {
  readonly status: number;
  readonly code: CloudErrorCode;
  readonly retryAfterSeconds?: number;

  constructor(
    status: number,
    code: CloudErrorCode,
    message: string,
    retryAfterSeconds?: number,
  ) {
    super(message);
    this.name = "HttpError";
    this.status = status;
    this.code = code;
    this.retryAfterSeconds = retryAfterSeconds;
  }
}

export const API_VERSION = "1.0.0";
export const MAX_JSON_BODY_BYTES = 256 * 1024;
export const MAX_ASSETS_PER_BOARD = 500;

export const ALLOWED_ASSET_MIMES = new Set<string>([
  "image/png",
  "image/jpeg",
  "image/webp",
  "image/bmp",
  "image/gif",
  "image/svg+xml",
  "application/pdf",
]);

export const SHA256_HEX_RE = /^[0-9a-f]{64}$/;
export const INVITE_CODE_RE = /^[A-Z2-9]{4}-[A-Z2-9]{4}$/;

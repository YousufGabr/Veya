import { decode as cborDecode, encode as cborEncode } from "cborg";
import { ALLOWED_ASSET_MIMES, SHA256_HEX_RE } from "../env";

export const LIVE_CLOSE_CODES = {
  UNAUTHORIZED: 4001,
  FORBIDDEN: 4003,
  NOT_FOUND: 4004,
  ROOM_FULL: 4008,
  REPLACED: 4009,
  RATE_LIMITED: 4029,
} as const;

export const MAX_CHANGES_PER_OP = 2000;
export const MAX_ASSETS_PER_OP = 200;
export const MAX_STYLE_BYTES = 1024;
export const MAX_TITLE_CHARS = 120;
export const MAX_OBJECT_CBOR_BYTES = 256 * 1024;
export const MAX_ID_CHARS = 64;
export const MAX_COORD_ABS = 1e9;
export const MAX_LIVE_INK_BYTES = 60_000;
export const MAX_CURSOR_PATH_BYTES = 512; // up to 32 little-endian float64 (x, y) pairs
export const MAX_PREVIEW_OBJECTS = 50;
export const MAX_PREVIEW_TOTAL_BYTES = 131_072;
export const MAX_PREVIEW_IDS = 500;

export interface LiveAssetMeta {
  hash: string;
  mime: string;
  size: number;
}

export interface LiveObjectBlob {
  id: string;
  cbor: Uint8Array;
}

export interface LiveChange {
  id: string;
  cbor: Uint8Array | null;
}

export interface LivePeerInfo {
  userId: string;
  displayName: string;
  avatarUrl: string;
  color: number;
  isHost: boolean;
  /** Set by the host for this person. Absent: the room's read-only setting applies. */
  access?: LiveUserAccess;
}

export type LiveUserAccess = "edit" | "view";

export interface LiveBannedUser {
  userId: string;
  displayName: string;
}

export interface LiveLockInfo {
  objectId: string;
  ownerUserId: string;
  ownerName: string;
  expiresAt: number;
}

export interface LiveOpEntry {
  seq: number;
  userId: string;
  changes: LiveChange[];
  style?: Uint8Array;
  title?: string;
  addedAssets?: LiveAssetMeta[];
}

export interface LiveBatchedOpEntry extends LiveOpEntry {
  clientOpId: string;
}

export type ClientMessage =
  | {
      t: "hello";
      clientVersion: string;
      sinceSeq?: number;
      deviceName?: string;
    }
  | {
      t: "op";
      clientOpId: string;
      changes: LiveChange[];
      style?: Uint8Array;
      title?: string;
      addedAssets?: LiveAssetMeta[];
    }
  | {
      t: "live_ink";
      done?: boolean;
      reset?: boolean;
      from?: number;
      origin?: [number, number];
      texture?: number;
      color?: number;
      thickness?: number;
      points?: Uint8Array;
      stablePoints?: number;
    }
  | {
      t: "live_preview";
      kind: "clear" | "objects" | "lift";
      objects?: Uint8Array[];
      ids?: string[];
      matrix?: [number, number, number, number, number, number];
    }
  | {
      t: "live_ink";
      userId: string;
      done?: boolean;
      reset?: boolean;
      from?: number;
      origin?: [number, number];
      texture?: number;
      color?: number;
      thickness?: number;
      points?: Uint8Array;
      stablePoints?: number;
    }
  | {
      t: "live_preview";
      userId: string;
      kind: "clear" | "objects" | "lift";
      objects?: Uint8Array[];
      ids?: string[];
      matrix?: [number, number, number, number, number, number];
    }
  | {
      t: "cursor";
      x: number;
      y: number;
      tool: number;
      path?: Uint8Array;
    }
  | {
      t: "lock_acquire";
      objectId: string;
    }
  | {
      t: "lock_release";
      objectId: string;
    }
  | {
      t: "host_control";
      action: "set_read_only" | "set_locked" | "kick_user" | "ban_user" | "unban_user" | "set_user_read_only" | "end_room";
      value?: boolean;
      userId?: string;
    }
  | {
      t: "ping";
      ts: number;
    };

export type ServerMessage =
  | {
      t: "welcome";
      code: string;
      sessionId: string;
      userId: string;
      hostUserId: string;
      color: number;
      seq: number;
      title: string;
      style: Uint8Array;
      readOnly: boolean;
      locked: boolean;
      peers: LivePeerInfo[];
      locks: LiveLockInfo[];
      assets: LiveAssetMeta[];
      catchUp: boolean;
      objects?: LiveObjectBlob[];
      ops?: LiveOpEntry[];
    }
  | {
      t: "ack";
      clientOpId: string;
      seq: number;
    }
  | {
      t: "op";
      seq: number;
      userId: string;
      changes: LiveChange[];
      style?: Uint8Array;
      title?: string;
      addedAssets?: LiveAssetMeta[];
    }
  | {
      t: "live_ink";
      userId: string;
      done?: boolean;
      reset?: boolean;
      from?: number;
      origin?: [number, number];
      texture?: number;
      color?: number;
      thickness?: number;
      points?: Uint8Array;
      stablePoints?: number;
    }
  | {
      t: "live_preview";
      userId: string;
      kind: "clear" | "objects" | "lift";
      objects?: Uint8Array[];
      ids?: string[];
      matrix?: [number, number, number, number, number, number];
    }
  | {
      t: "cursor";
      userId: string;
      x: number;
      y: number;
      tool: number;
      path?: Uint8Array;
    }
  | {
      t: "presence";
      event: "joined" | "left";
      peer: LivePeerInfo;
    }
  | {
      t: "lock_state";
      objectId: string;
      ownerUserId: string;
      ownerName: string;
      granted: boolean;
      expiresAt: number;
    }
  | {
      t: "room_settings";
      readOnly: boolean;
      locked: boolean;
      title: string;
    }
  | {
      // "room": the room's read-only setting applies again.
      t: "user_access";
      userId: string;
      access: LiveUserAccess | "room";
    }
  | {
      // Sent to the host only.
      t: "ban_list";
      users: LiveBannedUser[];
    }
  | {
      t: "room_ended";
      reason: "host_ended" | "expired";
      assetGraceUntil: number;
    }
  | {
      t: "asset_ready";
      asset: LiveAssetMeta;
    }
  | {
      t: "error";
      code: string;
      message: string;
      clientOpId?: string;
    }
  | {
      t: "pong";
      ts: number;
    };

export class ProtocolError extends Error {
  readonly code: string;
  readonly clientOpId?: string;

  constructor(message: string, code = "invalid_data", clientOpId?: string) {
    super(message);
    this.name = "ProtocolError";
    this.code = code;
    this.clientOpId = clientOpId;
  }
}

function isPlainRecord(v: unknown): v is Record<string, unknown> {
  return typeof v === "object" && v !== null && !Array.isArray(v) && !(v instanceof Uint8Array);
}

function asNonEmptyString(v: unknown, maxLen: number, field: string): string {
  if (typeof v !== "string") throw new ProtocolError(`${field} must be a string`);
  const trimmed = v.trim();
  if (trimmed.length === 0 || trimmed.length > maxLen) {
    throw new ProtocolError(`${field} length out of range`);
  }
  return trimmed;
}

function asIdString(v: unknown, field: string): string {
  if (typeof v !== "string" || v.length === 0 || v.length > MAX_ID_CHARS) {
    throw new ProtocolError(`${field} must be a non-empty string up to ${MAX_ID_CHARS} chars`);
  }
  return v;
}

function asSafeNonNegInt(v: unknown, field: string): number {
  if (typeof v !== "number" || !Number.isSafeInteger(v) || v < 0) {
    throw new ProtocolError(`${field} must be a non-negative integer`);
  }
  return v;
}

function asFiniteNumber(v: unknown, min: number, max: number, field: string): number {
  if (typeof v !== "number" || !Number.isFinite(v) || v < min || v > max) {
    throw new ProtocolError(`${field} out of range`);
  }
  return v;
}

function asBytes(v: unknown, maxLen: number, field: string): Uint8Array {
  if (!(v instanceof Uint8Array)) {
    throw new ProtocolError(`${field} must be bytes`);
  }
  if (v.byteLength > maxLen) {
    throw new ProtocolError(`${field} exceeds max byte length (${maxLen})`, "too_large");
  }
  return v;
}

function parseAssetMetaArray(raw: unknown): LiveAssetMeta[] {
  if (!Array.isArray(raw) || raw.length > MAX_ASSETS_PER_OP) {
    throw new ProtocolError("addedAssets must be an array within limits");
  }
  const out: LiveAssetMeta[] = [];
  for (const item of raw) {
    if (!isPlainRecord(item)) throw new ProtocolError("asset entry must be a map");
    if (typeof item.hash !== "string" || !SHA256_HEX_RE.test(item.hash)) {
      throw new ProtocolError("asset.hash must be 64-char lowercase sha256 hex");
    }
    if (typeof item.mime !== "string" || !ALLOWED_ASSET_MIMES.has(item.mime)) {
      throw new ProtocolError("asset.mime is not allowed");
    }
    const size = asSafeNonNegInt(item.size, "asset.size");
    if (size === 0) throw new ProtocolError("asset.size must be positive");
    out.push({ hash: item.hash, mime: item.mime, size });
  }
  return out;
}

function parseChangesArray(raw: unknown): LiveChange[] {
  if (!Array.isArray(raw) || raw.length > MAX_CHANGES_PER_OP) {
    throw new ProtocolError("changes must be an array within limits");
  }
  const out: LiveChange[] = [];
  for (const item of raw) {
    if (!isPlainRecord(item)) throw new ProtocolError("change entry must be a map");
    const id = asIdString(item.id, "change.id");
    if (item.cbor === null || item.cbor === undefined) {
      out.push({ id, cbor: null });
    } else {
      const cbor = asBytes(item.cbor, MAX_OBJECT_CBOR_BYTES, "change.cbor");
      if (cbor.byteLength === 0) throw new ProtocolError("change.cbor cannot be empty");
      out.push({ id, cbor });
    }
  }
  return out;
}

export function encodeServerMessage(msg: ServerMessage): Uint8Array {
  return cborEncode(msg);
}

export function encodeClientMessage(msg: ClientMessage): Uint8Array {
  return cborEncode(msg);
}

export function encodeOpPayload(entry: Omit<LiveOpEntry, "seq" | "userId">): Uint8Array {
  const payload: Record<string, unknown> = { changes: entry.changes };
  if (entry.style !== undefined) payload.style = entry.style;
  if (entry.title !== undefined) payload.title = entry.title;
  if (entry.addedAssets !== undefined && entry.addedAssets.length > 0) {
    payload.addedAssets = entry.addedAssets;
  }
  return cborEncode(payload);
}

export function decodeOpPayload(bytes: Uint8Array): Omit<LiveOpEntry, "seq" | "userId"> {
  const raw = cborDecode(bytes);
  if (!isPlainRecord(raw)) throw new ProtocolError("stored op payload must be a map");
  const changes = parseChangesArray(raw.changes);
  const out: Omit<LiveOpEntry, "seq" | "userId"> = { changes };
  if (raw.style !== undefined) out.style = asBytes(raw.style, MAX_STYLE_BYTES, "style");
  if (raw.title !== undefined) out.title = asNonEmptyString(raw.title, MAX_TITLE_CHARS, "title");
  if (raw.addedAssets !== undefined) out.addedAssets = parseAssetMetaArray(raw.addedAssets);
  return out;
}

export function encodeOpBatchPayload(entries: LiveBatchedOpEntry[]): Uint8Array {
  const batch = entries.map((entry) => {
    const out: Record<string, unknown> = {
      seq: entry.seq,
      userId: entry.userId,
      clientOpId: entry.clientOpId,
      changes: entry.changes,
    };
    if (entry.style !== undefined) out.style = entry.style;
    if (entry.title !== undefined) out.title = entry.title;
    if (entry.addedAssets !== undefined && entry.addedAssets.length > 0) {
      out.addedAssets = entry.addedAssets;
    }
    return out;
  });
  return cborEncode({ batch });
}

export function decodeStoredOpRow(
  rowSeq: number,
  rowUserId: string,
  bytes: Uint8Array,
): LiveBatchedOpEntry[] {
  const raw = cborDecode(bytes);
  if (!isPlainRecord(raw)) throw new ProtocolError("stored op payload must be a map");
  if (Array.isArray(raw.batch)) {
    const out: LiveBatchedOpEntry[] = [];
    for (const item of raw.batch) {
      if (!isPlainRecord(item)) throw new ProtocolError("batched op entry must be a map");
      const entry: LiveBatchedOpEntry = {
        seq: asSafeNonNegInt(item.seq, "batch.seq"),
        userId: typeof item.userId === "string" ? item.userId : rowUserId,
        clientOpId: typeof item.clientOpId === "string" ? item.clientOpId : "",
        changes: parseChangesArray(item.changes),
      };
      if (item.style !== undefined) entry.style = asBytes(item.style, MAX_STYLE_BYTES, "style");
      if (item.title !== undefined) entry.title = asNonEmptyString(item.title, MAX_TITLE_CHARS, "title");
      if (item.addedAssets !== undefined) entry.addedAssets = parseAssetMetaArray(item.addedAssets);
      out.push(entry);
    }
    return out;
  }
  const legacy = decodeOpPayload(bytes);
  return [{ seq: rowSeq, userId: rowUserId, clientOpId: "", ...legacy }];
}

export function encodeObjectChunk(entries: Array<[string, Uint8Array]>): Uint8Array {
  return cborEncode(entries);
}

export function decodeObjectChunk(bytes: Uint8Array): Array<[string, Uint8Array]> {
  const raw = cborDecode(bytes);
  if (!Array.isArray(raw)) throw new ProtocolError("object chunk must be an array");
  const out: Array<[string, Uint8Array]> = [];
  for (const item of raw) {
    if (!Array.isArray(item) || item.length !== 2) continue;
    const id = item[0];
    const cbor = item[1];
    if (typeof id === "string" && cbor instanceof Uint8Array) {
      out.push([id, cbor]);
    }
  }
  return out;
}

export function decodeServerMessage(bytes: Uint8Array): ServerMessage {
  const raw = cborDecode(bytes);
  if (!isPlainRecord(raw) || typeof raw.t !== "string") {
    throw new ProtocolError("Invalid server frame");
  }
  return raw as unknown as ServerMessage;
}

export function decodeClientMessage(
  rawInput: ArrayBuffer | Uint8Array,
  maxBytes: number,
): ClientMessage {
  const bytes = rawInput instanceof Uint8Array ? rawInput : new Uint8Array(rawInput);
  if (bytes.byteLength === 0) {
    throw new ProtocolError("Empty binary frame");
  }
  if (bytes.byteLength > maxBytes) {
    throw new ProtocolError(`Message exceeds maximum size of ${maxBytes} bytes`, "too_large");
  }

  let decoded: unknown;
  try {
    decoded = cborDecode(bytes);
  } catch {
    throw new ProtocolError("Malformed CBOR frame");
  }

  if (!isPlainRecord(decoded) || typeof decoded.t !== "string") {
    throw new ProtocolError("Frame must be a CBOR map with string field 't'");
  }

  switch (decoded.t) {
    case "hello": {
      const clientVersion = asNonEmptyString(decoded.clientVersion, 32, "clientVersion");
      const msg: ClientMessage = { t: "hello", clientVersion };
      if (decoded.sinceSeq !== undefined) {
        msg.sinceSeq = asSafeNonNegInt(decoded.sinceSeq, "sinceSeq");
      }
      if (decoded.deviceName !== undefined) {
        msg.deviceName = asNonEmptyString(decoded.deviceName, 80, "deviceName");
      }
      return msg;
    }

    case "op": {
      const clientOpId = asIdString(decoded.clientOpId, "clientOpId");
      try {
        const changes = decoded.changes === undefined ? [] : parseChangesArray(decoded.changes);
        const msg: Extract<ClientMessage, { t: "op" }> = {
          t: "op",
          clientOpId,
          changes,
        };
        if (decoded.style !== undefined) {
          msg.style = asBytes(decoded.style, MAX_STYLE_BYTES, "style");
        }
        if (decoded.title !== undefined) {
          msg.title = asNonEmptyString(decoded.title, MAX_TITLE_CHARS, "title");
        }
        if (decoded.addedAssets !== undefined) {
          msg.addedAssets = parseAssetMetaArray(decoded.addedAssets);
        }
        if (
          msg.changes.length === 0 &&
          msg.style === undefined &&
          msg.title === undefined &&
          (!msg.addedAssets || msg.addedAssets.length === 0)
        ) {
          throw new ProtocolError("Empty op", "invalid_data", clientOpId);
        }
        return msg;
      } catch (err) {
        if (err instanceof ProtocolError) {
          throw new ProtocolError(err.message, err.code, clientOpId);
        }
        throw err;
      }
    }

    case "live_ink": {
      if (decoded.done === true) {
        return { t: "live_ink", done: true };
      }
      const points = asBytes(decoded.points, MAX_LIVE_INK_BYTES, "points");
      if (points.byteLength === 0 || points.byteLength % 12 !== 0) {
        throw new ProtocolError("live_ink.points must be a non-empty multiple of 12 bytes");
      }
      const msg: Extract<ClientMessage, { t: "live_ink" }> = {
        t: "live_ink",
        points,
      };
      if (decoded.reset !== undefined) {
        if (typeof decoded.reset !== "boolean") {
          throw new ProtocolError("live_ink.reset must be a boolean");
        }
        msg.reset = decoded.reset;
      }
      if (decoded.from !== undefined) {
        // Index of the first point in this chunk; the receiver replaces everything from there on.
        msg.from = asSafeNonNegInt(decoded.from, "from");
      }
      if (decoded.origin !== undefined) {
        if (!Array.isArray(decoded.origin) || decoded.origin.length !== 2) {
          throw new ProtocolError("live_ink.origin must be [x, y]");
        }
        msg.origin = [
          asFiniteNumber(decoded.origin[0], -MAX_COORD_ABS, MAX_COORD_ABS, "origin[0]"),
          asFiniteNumber(decoded.origin[1], -MAX_COORD_ABS, MAX_COORD_ABS, "origin[1]"),
        ];
      }
      if (decoded.texture !== undefined) {
        const tex = asSafeNonNegInt(decoded.texture, "texture");
        if (tex > 3) throw new ProtocolError("live_ink.texture out of range");
        msg.texture = tex;
      }
      if (decoded.color !== undefined) {
        const col = asSafeNonNegInt(decoded.color, "color");
        if (col > 0xffffffff) throw new ProtocolError("live_ink.color out of range");
        msg.color = col;
      }
      if (decoded.thickness !== undefined) {
        msg.thickness = asFiniteNumber(decoded.thickness, 0.1, 500, "thickness");
      }
      if (decoded.stablePoints !== undefined) {
        msg.stablePoints = asSafeNonNegInt(decoded.stablePoints, "stablePoints");
      }
      return msg;
    }

    case "live_preview": {
      const kind = decoded.kind;
      if (kind === "clear") {
        return { t: "live_preview", kind: "clear" };
      }
      if (kind === "objects") {
        if (!Array.isArray(decoded.objects) || decoded.objects.length === 0 || decoded.objects.length > MAX_PREVIEW_OBJECTS) {
          throw new ProtocolError("live_preview.objects must be a non-empty array within limits");
        }
        const objects: Uint8Array[] = [];
        let total = 0;
        for (const item of decoded.objects) {
          const b = asBytes(item, MAX_OBJECT_CBOR_BYTES, "objects[]");
          if (b.byteLength === 0) throw new ProtocolError("live_preview.objects entry cannot be empty");
          total += b.byteLength;
          if (total > MAX_PREVIEW_TOTAL_BYTES) {
            throw new ProtocolError("live_preview.objects exceeds total byte limit", "too_large");
          }
          objects.push(b);
        }
        return { t: "live_preview", kind: "objects", objects };
      }
      if (kind === "lift") {
        if (!Array.isArray(decoded.ids) || decoded.ids.length === 0 || decoded.ids.length > MAX_PREVIEW_IDS) {
          throw new ProtocolError("live_preview.ids must be a non-empty array within limits");
        }
        const ids = decoded.ids.map((v) => asIdString(v, "ids[]"));
        if (!Array.isArray(decoded.matrix) || decoded.matrix.length !== 6) {
          throw new ProtocolError("live_preview.matrix must have 6 elements");
        }
        const matrix: [number, number, number, number, number, number] = [
          asFiniteNumber(decoded.matrix[0], -MAX_COORD_ABS, MAX_COORD_ABS, "matrix[0]"),
          asFiniteNumber(decoded.matrix[1], -MAX_COORD_ABS, MAX_COORD_ABS, "matrix[1]"),
          asFiniteNumber(decoded.matrix[2], -MAX_COORD_ABS, MAX_COORD_ABS, "matrix[2]"),
          asFiniteNumber(decoded.matrix[3], -MAX_COORD_ABS, MAX_COORD_ABS, "matrix[3]"),
          asFiniteNumber(decoded.matrix[4], -MAX_COORD_ABS, MAX_COORD_ABS, "matrix[4]"),
          asFiniteNumber(decoded.matrix[5], -MAX_COORD_ABS, MAX_COORD_ABS, "matrix[5]"),
        ];
        return { t: "live_preview", kind: "lift", ids, matrix };
      }
      throw new ProtocolError("Unknown live_preview kind");
    }

    case "cursor": {
      const x = asFiniteNumber(decoded.x, -MAX_COORD_ABS, MAX_COORD_ABS, "x");
      const y = asFiniteNumber(decoded.y, -MAX_COORD_ABS, MAX_COORD_ABS, "y");
      const tool = asSafeNonNegInt(decoded.tool, "tool");
      if (tool > 20) throw new ProtocolError("tool out of range");
      const msg: Extract<ClientMessage, { t: "cursor" }> = { t: "cursor", x, y, tool };
      if (decoded.path !== undefined) {
        const path = asBytes(decoded.path, MAX_CURSOR_PATH_BYTES, "path");
        if (path.byteLength === 0 || path.byteLength % 16 !== 0) {
          throw new ProtocolError("cursor.path must be a non-empty multiple of 16 bytes");
        }
        const view = new DataView(path.buffer, path.byteOffset, path.byteLength);
        for (let off = 0; off < path.byteLength; off += 8) {
          const v = view.getFloat64(off, true);
          if (!Number.isFinite(v) || Math.abs(v) > MAX_COORD_ABS) {
            throw new ProtocolError("cursor.path coordinate out of range");
          }
        }
        msg.path = path;
      }
      return msg;
    }

    case "lock_acquire": {
      const objectId = asIdString(decoded.objectId, "objectId");
      return { t: "lock_acquire", objectId };
    }

    case "lock_release": {
      const objectId = asIdString(decoded.objectId, "objectId");
      return { t: "lock_release", objectId };
    }

    case "host_control": {
      const action = decoded.action;
      if (action === "set_read_only" || action === "set_locked") {
        if (typeof decoded.value !== "boolean") {
          throw new ProtocolError(`host_control.${action} requires boolean value`);
        }
        return { t: "host_control", action, value: decoded.value };
      }
      if (action === "kick_user" || action === "ban_user" || action === "unban_user") {
        const userId = asNonEmptyString(decoded.userId, 128, "userId");
        return { t: "host_control", action, userId };
      }
      if (action === "set_user_read_only") {
        if (typeof decoded.value !== "boolean") {
          throw new ProtocolError(`host_control.${action} requires boolean value`);
        }
        const userId = asNonEmptyString(decoded.userId, 128, "userId");
        return { t: "host_control", action, value: decoded.value, userId };
      }
      if (action === "end_room") {
        return { t: "host_control", action };
      }
      throw new ProtocolError("Unknown host_control action");
    }

    case "ping": {
      const ts = asSafeNonNegInt(decoded.ts, "ts");
      return { t: "ping", ts };
    }

    default:
      throw new ProtocolError(`Unknown message type: ${decoded.t}`);
  }
}

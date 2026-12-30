import {
  ALLOWED_ASSET_MIMES,
  getLimits,
  MAX_ASSETS_PER_BOARD,
  SHA256_HEX_RE,
  type Env,
} from "../env";
import { deleteObjectsBestEffort, S3ObjectStore, type ObjectStore } from "../storage";
import {
  decodeClientMessage,
  decodeObjectChunk,
  decodeStoredOpRow,
  encodeObjectChunk,
  encodeOpBatchPayload,
  encodeServerMessage,
  LIVE_CLOSE_CODES,
  MAX_OBJECT_CBOR_BYTES,
  MAX_STYLE_BYTES,
  MAX_TITLE_CHARS,
  ProtocolError,
  type LiveAssetMeta,
  type LiveBannedUser,
  type LiveBatchedOpEntry,
  type LiveLockInfo,
  type LiveObjectBlob,
  type LiveOpEntry,
  type LivePeerInfo,
  type LiveUserAccess,
  type ServerMessage,
} from "./protocol";
import type { SqlLike } from "./UserRooms";

const LOCK_TTL_MS = 15_000;
const MAX_LOCKS_PER_PEER = 24;
const MAX_ATTACHMENT_BYTES = 1800; // Cloudflare DO serializeAttachment hard cap is 2048 bytes
const MAX_RETAINED_OPS = 500;
const MAX_OPS_ROWS_BEFORE_PRUNE = 60;
const MAX_RETAINED_CLIENT_OPS = 2000;
const MAX_OBJECTS_PER_CHUNK = 64;
const MAX_CHUNK_BYTES = 256 * 1024;
const DEFAULT_FLUSH_DELAY_MS = 2500;
const MAX_BATCH_OPS = 25;
const MAX_BATCH_BYTES = 256 * 1024;
const MAX_SEED_OBJECTS = 20_000;
const MAX_LISTED_BANS = 200;

const PEER_COLORS: readonly number[] = [
  0xff2563eb, // blue
  0xffdc2626, // red
  0xff16a34a, // green
  0xff9333ea, // purple
  0xffea580c, // orange
  0xff0891b2, // cyan
  0xffdb2777, // pink
  0xffca8a04, // amber
  0xff4f46e5, // indigo
  0xff0d9488, // teal
  0xffc026d3, // fuchsia
  0xff65a30d, // lime
];

export interface PeerAttachment {
  sessionId: string;
  userId: string;
  displayName: string;
  avatarUrl: string;
  color: number;
  isHost: boolean;
  replaced?: boolean;
  locks?: Record<string, number>; // objectId -> expiresAt ms
}

export interface WebSocketLike {
  send(data: ArrayBuffer | Uint8Array | string): void;
  close(code?: number, reason?: string): void;
  serializeAttachment(value: unknown): void;
  deserializeAttachment(): unknown;
}

export interface LiveRoomStorageLike {
  sql: SqlLike;
  setAlarm(scheduledTime: number): Promise<void>;
  deleteAlarm(): Promise<void>;
  deleteAll(): Promise<void>;
}

export interface LiveRoomStateLike {
  storage: LiveRoomStorageLike;
  acceptWebSocket(ws: WebSocketLike, tags?: string[]): void;
  getWebSockets(tag?: string): WebSocketLike[];
  waitUntil?(promise: Promise<unknown>): void;
}

export interface LiveRoomDeps {
  getStore?: (env: Env) => ObjectStore;
  now?: () => number;
  createWebSocketPair?: () => [WebSocketLike, WebSocketLike];
  createUpgradeResponse?: (client: WebSocketLike) => Response;
  flushDelayMs?: number;
}

interface PendingOpItem {
  entry: LiveBatchedOpEntry;
  senderWs: WebSocketLike;
  approxBytes: number;
}

function defaultCreateWebSocketPair(): [WebSocketLike, WebSocketLike] {
  const pair = new WebSocketPair();
  return [pair[0] as unknown as WebSocketLike, pair[1] as unknown as WebSocketLike];
}

function defaultCreateUpgradeResponse(client: WebSocketLike): Response {
  return new Response(null, {
    status: 101,
    webSocket: client as unknown as WebSocket,
  } as ResponseInit);
}

const textEncoder = new TextEncoder();
const textDecoder = new TextDecoder();

function toBytes(v: unknown): Uint8Array {
  if (v instanceof Uint8Array) return v;
  if (v instanceof ArrayBuffer) return new Uint8Array(v);
  if (ArrayBuffer.isView(v)) return new Uint8Array(v.buffer, v.byteOffset, v.byteLength);
  if (typeof v === "string") return textEncoder.encode(v);
  return new Uint8Array(0);
}

function fromBase64(b64: string): Uint8Array {
  const bin = atob(b64);
  const out = new Uint8Array(bin.length);
  for (let i = 0; i < bin.length; i++) out[i] = bin.charCodeAt(i);
  return out;
}

function generateSessionId(): string {
  const bytes = new Uint8Array(8);
  crypto.getRandomValues(bytes);
  let hex = "";
  for (const b of bytes) hex += b.toString(16).padStart(2, "0");
  return `s_${hex}`;
}

function pickPeerColor(userId: string, usedColors: Set<number>): number {
  let hash = 2166136261;
  for (let i = 0; i < userId.length; i++) {
    hash ^= userId.charCodeAt(i);
    hash = Math.imul(hash, 16777619);
  }
  const start = (hash >>> 0) % PEER_COLORS.length;
  for (let offset = 0; offset < PEER_COLORS.length; offset++) {
    const candidate = PEER_COLORS[(start + offset) % PEER_COLORS.length]!;
    if (!usedColors.has(candidate)) return candidate;
  }
  return PEER_COLORS[start]!;
}

function clientOpKey(userId: string, clientOpId: string): string {
  return `${userId}\0${clientOpId}`;
}

/**
 * Hibernatable SQLite Durable Object hosting a single collaborative Live Room.
 *
 * Storage optimization:
 * - room_meta and user_access are cached in memory per wake (0 per-frame SQL reads).
 * - Soft locks live on each WebSocket's attachment (0 SQL reads/writes, survive hibernation).
 * - Objects are packed into rowid object_chunks (64 objects / 256 KB per row).
 * - Committed ops broadcast immediately for zero latency while SQLite commits are batched
 *   and acks are held until commit succeeds (crash-safe via client outbox resend).
 */
export class LiveRoom {
  private readonly ctx: LiveRoomStateLike;
  private readonly env: Env;
  private readonly getStore: (env: Env) => ObjectStore;
  private readonly nowFn: () => number;
  private readonly createWsPair: () => [WebSocketLike, WebSocketLike];
  private readonly createUpgradeRes: (client: WebSocketLike) => Response;
  private readonly flushDelayMs: number;

  private schemaReady = false;
  private metaLoaded = false;
  private metaCache = new Map<string, Uint8Array>();

  private accessLoaded = false;
  private accessCache = new Map<string, LiveUserAccess>();

  private objectsLoaded = false;
  private hasLegacyObjectsTable = false;
  private objectsMap = new Map<string, Uint8Array>();
  private chunkOfObject = new Map<string, number>(); // -1 = legacy objects table
  private chunkMembers = new Map<number, Set<string>>();
  private chunkSizes = new Map<number, number>();
  private activeChunkId = 0;
  private nextChunkId = 1;
  private dirtyChunks = new Set<number>();
  private dirtyLegacyDeletes = new Set<string>();

  private opsLoaded = false;
  private lastSeq = 0;
  private opsRowCount = 0;
  private recentClientOps = new Map<string, number>(); // `${userId}\0${clientOpId}` -> seq

  private pendingOps: PendingOpItem[] = [];
  private pendingBatchBytes = 0;
  private dirtyStyle = false;
  private dirtyTitle = false;
  private flushTimer: ReturnType<typeof setTimeout> | null = null;
  private flushPromise: Promise<void> | null = null;

  constructor(ctx: LiveRoomStateLike, env: Env, deps: LiveRoomDeps = {}) {
    this.ctx = ctx;
    this.env = env;
    this.getStore = deps.getStore ?? ((e) => new S3ObjectStore(e));
    this.nowFn = deps.now ?? (() => Date.now());
    this.createWsPair = deps.createWebSocketPair ?? defaultCreateWebSocketPair;
    this.createUpgradeRes = deps.createUpgradeResponse ?? defaultCreateUpgradeResponse;
    this.flushDelayMs = deps.flushDelayMs ?? DEFAULT_FLUSH_DELAY_MS;
  }

  private get sql(): SqlLike {
    return this.ctx.storage.sql;
  }

  private resetCaches(): void {
    this.cancelFlushTimer();
    this.schemaReady = false;
    this.metaLoaded = false;
    this.metaCache.clear();
    this.accessLoaded = false;
    this.accessCache.clear();
    this.objectsLoaded = false;
    this.hasLegacyObjectsTable = false;
    this.objectsMap.clear();
    this.chunkOfObject.clear();
    this.chunkMembers.clear();
    this.chunkSizes.clear();
    this.activeChunkId = 0;
    this.nextChunkId = 1;
    this.dirtyChunks.clear();
    this.dirtyLegacyDeletes.clear();
    this.opsLoaded = false;
    this.lastSeq = 0;
    this.opsRowCount = 0;
    this.recentClientOps.clear();
    this.pendingOps = [];
    this.pendingBatchBytes = 0;
    this.dirtyStyle = false;
    this.dirtyTitle = false;
    this.flushPromise = null;
  }

  private hasTable(name: string): boolean {
    const rows = this.sql
      .exec("SELECT 1 AS ok FROM sqlite_master WHERE type = 'table' AND name = ?", name)
      .toArray();
    return rows.length > 0;
  }

  private ensureSchema(): void {
    if (this.schemaReady) return;
    this.sql.exec(`
      CREATE TABLE IF NOT EXISTS room_meta (
        key   TEXT PRIMARY KEY,
        value BLOB NOT NULL
      )
    `);
    this.sql.exec(`
      CREATE TABLE IF NOT EXISTS object_chunks (
        chunk_id INTEGER PRIMARY KEY,
        cbor     BLOB NOT NULL
      )
    `);
    this.sql.exec(`
      CREATE TABLE IF NOT EXISTS assets (
        hash   TEXT PRIMARY KEY,
        mime   TEXT NOT NULL,
        size   INTEGER NOT NULL,
        s3_key TEXT NOT NULL
      )
    `);
    this.sql.exec(`
      CREATE TABLE IF NOT EXISTS ops (
        seq     INTEGER PRIMARY KEY,
        user_id TEXT NOT NULL,
        payload BLOB NOT NULL,
        ts      INTEGER NOT NULL
      )
    `);
    this.sql.exec(`
      CREATE TABLE IF NOT EXISTS banned_users (
        user_id   TEXT PRIMARY KEY,
        banned_at INTEGER NOT NULL
      )
    `);
    // Apart from banned_users, so that rooms created before names were kept go on working.
    this.sql.exec(`
      CREATE TABLE IF NOT EXISTS banned_names (
        user_id      TEXT PRIMARY KEY,
        display_name TEXT NOT NULL
      )
    `);
    this.sql.exec(`
      CREATE TABLE IF NOT EXISTS room_members (
        user_id   TEXT PRIMARY KEY,
        joined_at INTEGER NOT NULL
      )
    `);
    this.sql.exec(`
      CREATE TABLE IF NOT EXISTS user_access (
        user_id  TEXT PRIMARY KEY,
        can_edit INTEGER NOT NULL
      )
    `);
    this.schemaReady = true;
  }

  private ensureMetaLoaded(): void {
    if (this.metaLoaded) return;
    this.metaCache.clear();
    const rows = this.sql.exec("SELECT key, value FROM room_meta").toArray();
    for (const r of rows) {
      if (r.key !== undefined && r.value !== undefined && r.value !== null) {
        this.metaCache.set(String(r.key), toBytes(r.value));
      }
    }
    this.metaLoaded = true;
  }

  private ensureAccessLoaded(): void {
    if (this.accessLoaded) return;
    this.accessCache.clear();
    const rows = this.sql.exec("SELECT user_id, can_edit FROM user_access").toArray();
    for (const r of rows) {
      this.accessCache.set(String(r.user_id), Number(r.can_edit) === 1 ? "edit" : "view");
    }
    this.accessLoaded = true;
  }

  private ensureObjectsLoaded(): void {
    if (this.objectsLoaded) return;
    this.objectsMap.clear();
    this.chunkOfObject.clear();
    this.chunkMembers.clear();
    this.chunkSizes.clear();
    this.activeChunkId = 0;
    this.nextChunkId = 1;
    this.dirtyChunks.clear();
    this.dirtyLegacyDeletes.clear();

    const chunkRows = this.sql
      .exec("SELECT chunk_id, cbor FROM object_chunks ORDER BY chunk_id ASC")
      .toArray();
    let maxChunkId = 0;
    for (const row of chunkRows) {
      const chunkId = Number(row.chunk_id);
      if (chunkId > maxChunkId) maxChunkId = chunkId;
      const entries = decodeObjectChunk(toBytes(row.cbor));
      const members = new Set<string>();
      let sizeBytes = 0;
      for (const [id, cbor] of entries) {
        this.objectsMap.set(id, cbor);
        this.chunkOfObject.set(id, chunkId);
        members.add(id);
        sizeBytes += id.length + cbor.byteLength + 8;
      }
      if (members.size > 0) {
        this.chunkMembers.set(chunkId, members);
        this.chunkSizes.set(chunkId, sizeBytes);
        this.activeChunkId = chunkId;
      }
    }
    this.nextChunkId = maxChunkId + 1;

    // Backwards compatibility: load any pre-upgrade rows from legacy `objects` table.
    this.hasLegacyObjectsTable = this.hasTable("objects");
    if (this.hasLegacyObjectsTable) {
      const legacyRows = this.sql.exec("SELECT id, cbor FROM objects").toArray();
      for (const row of legacyRows) {
        const id = String(row.id);
        if (!this.objectsMap.has(id)) {
          this.objectsMap.set(id, toBytes(row.cbor));
          this.chunkOfObject.set(id, -1);
        }
      }
    }

    this.objectsLoaded = true;
  }

  private ensureOpsLoaded(): void {
    if (this.opsLoaded) return;
    this.ensureMetaLoaded();
    const metaLastSeq = this.getMetaInt("last_seq", 0);
    const statsRow = this.sql
      .exec("SELECT COALESCE(MAX(seq), 0) AS max_seq, COUNT(*) AS cnt FROM ops")
      .toArray()[0];
    const maxOpsSeq = Number(statsRow?.max_seq ?? 0);
    this.opsRowCount = Number(statsRow?.cnt ?? 0);
    this.lastSeq = Math.max(metaLastSeq, maxOpsSeq);

    this.recentClientOps.clear();
    if (this.opsRowCount > 0) {
      const rows = this.sql
        .exec("SELECT seq, user_id, payload FROM ops ORDER BY seq ASC")
        .toArray();
      for (const row of rows) {
        const rowSeq = Number(row.seq);
        const rowUserId = String(row.user_id);
        const entries = decodeStoredOpRow(rowSeq, rowUserId, toBytes(row.payload));
        for (const entry of entries) {
          if (entry.seq > this.lastSeq) this.lastSeq = entry.seq;
          if (entry.clientOpId) {
            this.rememberClientOp(entry.userId, entry.clientOpId, entry.seq);
          }
        }
      }
    }

    // Backwards compatibility: hydrate dedup entries from legacy `client_ops` table if present.
    if (this.hasTable("client_ops")) {
      const legacyDedup = this.sql
        .exec("SELECT client_op_id, user_id, seq FROM client_ops ORDER BY seq ASC")
        .toArray();
      for (const row of legacyDedup) {
        const seq = Number(row.seq);
        if (seq > this.lastSeq) this.lastSeq = seq;
        this.rememberClientOp(String(row.user_id), String(row.client_op_id), seq);
      }
    }

    this.opsLoaded = true;
  }

  private rememberClientOp(userId: string, clientOpId: string, seq: number): void {
    if (!clientOpId) return;
    const key = clientOpKey(userId, clientOpId);
    if (this.recentClientOps.has(key)) {
      this.recentClientOps.delete(key);
    }
    this.recentClientOps.set(key, seq);
    while (this.recentClientOps.size > MAX_RETAINED_CLIENT_OPS) {
      const oldest = this.recentClientOps.keys().next().value;
      if (oldest === undefined) break;
      this.recentClientOps.delete(oldest);
    }
  }

  private lookupClientOp(userId: string, clientOpId: string): number | undefined {
    this.ensureOpsLoaded();
    return this.recentClientOps.get(clientOpKey(userId, clientOpId));
  }

  private setMetaText(key: string, value: string): void {
    const bytes = textEncoder.encode(value);
    this.setMetaBytes(key, bytes);
  }

  private setMetaBytes(key: string, value: Uint8Array): void {
    this.ensureMetaLoaded();
    this.metaCache.set(key, value);
    this.sql.exec("INSERT OR REPLACE INTO room_meta (key, value) VALUES (?, ?)", key, value);
  }

  private getMetaBytes(key: string): Uint8Array | null {
    this.ensureMetaLoaded();
    return this.metaCache.get(key) ?? null;
  }

  private getMetaText(key: string): string | null {
    const bytes = this.getMetaBytes(key);
    if (bytes === null) return null;
    return textDecoder.decode(bytes);
  }

  private getMetaInt(key: string, fallback = 0): number {
    const raw = this.getMetaText(key);
    if (raw === null) return fallback;
    const n = Number.parseInt(raw, 10);
    return Number.isSafeInteger(n) ? n : fallback;
  }

  private isInitialized(): boolean {
    return this.getMetaText("code") !== null;
  }

  private isEnded(): boolean {
    return this.getMetaText("ended") === "1";
  }

  private isReadOnly(): boolean {
    return this.getMetaText("read_only") === "1";
  }

  /** What the host set for this person, if anything. It stays when they leave and come back. */
  private accessOf(userId: string): LiveUserAccess | undefined {
    this.ensureAccessLoaded();
    return this.accessCache.get(userId);
  }

  private canEdit(userId: string): boolean {
    if (userId === this.getMetaText("host_user_id")) return true;
    const access = this.accessOf(userId);
    return access ? access === "edit" : !this.isReadOnly();
  }

  private peerInfo(att: PeerAttachment): LivePeerInfo {
    const access = att.isHost ? undefined : this.accessOf(att.userId);
    return {
      userId: att.userId,
      displayName: att.displayName,
      avatarUrl: att.avatarUrl,
      color: att.color,
      isHost: att.isHost,
      ...(access ? { access } : {}),
    };
  }

  // ---- Attachment-based soft locks (0 SQLite reads/writes, survive hibernation) ----

  private pruneLockMap(locks: Record<string, number> | undefined, now: number): {
    next: Record<string, number>;
    expired: string[];
  } {
    const next: Record<string, number> = {};
    const expired: string[] = [];
    if (!locks) return { next, expired };
    for (const [objectId, expiresAt] of Object.entries(locks)) {
      if (expiresAt > now) {
        next[objectId] = expiresAt;
      } else {
        expired.push(objectId);
      }
    }
    return { next, expired };
  }

  private enforceAttachmentBudget(att: PeerAttachment): PeerAttachment {
    if (!att.locks) return att;
    const entries = Object.entries(att.locks);
    if (entries.length === 0) {
      const { locks: _unused, ...rest } = att;
      void _unused;
      return rest;
    }

    // Keep most recently renewed locks when exceeding count cap or 2 KB Cloudflare attachment limit.
    entries.sort((a, b) => b[1] - a[1]);
    let trimmed = entries.slice(0, MAX_LOCKS_PER_PEER);

    const buildCandidate = (list: Array<[string, number]>): PeerAttachment => {
      if (list.length === 0) {
        const { locks: _unused, ...rest } = att;
        void _unused;
        return rest;
      }
      return { ...att, locks: Object.fromEntries(list) };
    };

    let candidate = buildCandidate(trimmed);
    while (trimmed.length > 0 && textEncoder.encode(JSON.stringify(candidate)).byteLength > MAX_ATTACHMENT_BYTES) {
      trimmed = trimmed.slice(0, trimmed.length - 1);
      candidate = buildCandidate(trimmed);
    }
    return candidate;
  }

  private serializePeerAttachment(ws: WebSocketLike, att: PeerAttachment): PeerAttachment {
    const safe = this.enforceAttachmentBudget(att);
    ws.serializeAttachment(safe);
    return safe;
  }

  private findActiveLock(objectId: string, now: number): LiveLockInfo | null {
    for (const ws of this.ctx.getWebSockets()) {
      const att = ws.deserializeAttachment() as PeerAttachment | null;
      if (!att || att.replaced || !att.locks) continue;
      const expiresAt = att.locks[objectId];
      if (expiresAt !== undefined && expiresAt > now) {
        return {
          objectId,
          ownerUserId: att.userId,
          ownerName: att.displayName,
          expiresAt,
        };
      }
    }
    return null;
  }

  private listActiveLocks(now: number): LiveLockInfo[] {
    const locks: LiveLockInfo[] = [];
    for (const ws of this.ctx.getWebSockets()) {
      const att = ws.deserializeAttachment() as PeerAttachment | null;
      if (!att || att.replaced || !att.locks) continue;
      const { next, expired } = this.pruneLockMap(att.locks, now);
      if (expired.length > 0) {
        this.serializePeerAttachment(ws, { ...att, locks: next });
      }
      for (const [objectId, expiresAt] of Object.entries(next)) {
        locks.push({
          objectId,
          ownerUserId: att.userId,
          ownerName: att.displayName,
          expiresAt,
        });
      }
    }
    return locks;
  }

  private releaseLocksForSocket(ws: WebSocketLike, att: PeerAttachment, excludeWs?: WebSocketLike): void {
    if (!att.locks) return;
    const ids = Object.keys(att.locks);
    if (ids.length === 0) return;
    const { locks: _unused, ...rest } = att;
    void _unused;
    ws.serializeAttachment(rest);
    for (const objectId of ids) {
      this.broadcast(
        {
          t: "lock_state",
          objectId,
          ownerUserId: "",
          ownerName: "",
          granted: false,
          expiresAt: 0,
        },
        excludeWs,
      );
    }
  }

  /** Frees the locks of everybody who may not edit (any more). */
  private releaseLocksOfViewers(): void {
    for (const ws of this.ctx.getWebSockets()) {
      const att = ws.deserializeAttachment() as PeerAttachment | null;
      if (!att || att.replaced || !att.locks) continue;
      if (this.canEdit(att.userId)) continue;
      this.releaseLocksForSocket(ws, att);
    }
  }

  private isLocked(): boolean {
    return this.getMetaText("locked") === "1";
  }

  private isBanned(userId: string): boolean {
    const rows = this.sql
      .exec("SELECT 1 AS ok FROM banned_users WHERE user_id = ?", userId)
      .toArray();
    return rows.length > 0;
  }

  private listBanned(): LiveBannedUser[] {
    return this.sql
      .exec(
        `SELECT b.user_id AS user_id, n.display_name AS display_name
         FROM banned_users b LEFT JOIN banned_names n ON n.user_id = b.user_id
         ORDER BY b.banned_at DESC LIMIT ?`,
        MAX_LISTED_BANS,
      )
      .toArray()
      .map((r) => ({
        userId: String(r.user_id),
        displayName: r.display_name ? String(r.display_name) : "Whiteboard User",
      }));
  }

  /** The host learns after each welcome who is banned; without bans there is nothing to send. */
  private sendBanListToHost(ws: WebSocketLike, att: PeerAttachment): void {
    if (!att.isHost) return;
    const users = this.listBanned();
    if (users.length > 0) this.sendTo(ws, { t: "ban_list", users });
  }

  /** Disconnects a user, frees their locks and ends their membership. A ban is recorded by the caller. */
  private removeUser(userId: string, reason: string): void {
    this.sql.exec("DELETE FROM room_members WHERE user_id = ?", userId);
    for (const sock of this.ctx.getWebSockets()) {
      const att = sock.deserializeAttachment() as PeerAttachment | null;
      if (!att || att.replaced || att.userId !== userId) continue;
      const releasedIds = att.locks ? Object.keys(att.locks) : [];
      const { locks: _unused, ...rest } = att;
      void _unused;
      sock.serializeAttachment({ ...rest, replaced: true });
      for (const objectId of releasedIds) {
        this.broadcast({
          t: "lock_state",
          objectId,
          ownerUserId: "",
          ownerName: "",
          granted: false,
          expiresAt: 0,
        });
      }
      try {
        sock.close(LIVE_CLOSE_CODES.FORBIDDEN, reason);
      } catch {
        // Ignore close errors.
      }
      this.broadcast({
        t: "presence",
        event: "left",
        peer: this.peerInfo(att),
      });
    }
  }

  private isMember(userId: string): boolean {
    const rows = this.sql
      .exec("SELECT 1 AS ok FROM room_members WHERE user_id = ?", userId)
      .toArray();
    return rows.length > 0;
  }

  private recordMember(userId: string, now: number): void {
    this.sql.exec(
      "INSERT OR IGNORE INTO room_members (user_id, joined_at) VALUES (?, ?)",
      userId,
      now,
    );
  }

  private listAssets(): LiveAssetMeta[] {
    return this.sql
      .exec("SELECT hash, mime, size FROM assets ORDER BY hash ASC")
      .toArray()
      .map((r) => ({
        hash: String(r.hash),
        mime: String(r.mime),
        size: Number(r.size),
      }));
  }

  private listObjects(): LiveObjectBlob[] {
    this.ensureObjectsLoaded();
    const out: LiveObjectBlob[] = [];
    for (const [id, cbor] of this.objectsMap) {
      out.push({ id, cbor });
    }
    out.sort((a, b) => (a.id < b.id ? -1 : a.id > b.id ? 1 : 0));
    return out;
  }

  // ---- Chunked object mutations & batched op flush ----

  private applyObjectMutation(id: string, cbor: Uint8Array | null): void {
    this.ensureObjectsLoaded();
    const prevChunk = this.chunkOfObject.get(id);
    const prevBytes = this.objectsMap.get(id);
    const prevEntrySize = prevBytes ? id.length + prevBytes.byteLength + 8 : 0;

    if (cbor === null) {
      if (prevChunk === undefined) return;
      this.objectsMap.delete(id);
      this.chunkOfObject.delete(id);
      if (prevChunk >= 0) {
        const members = this.chunkMembers.get(prevChunk);
        if (members) {
          members.delete(id);
          this.chunkSizes.set(prevChunk, Math.max(0, (this.chunkSizes.get(prevChunk) ?? 0) - prevEntrySize));
          this.dirtyChunks.add(prevChunk);
        }
      } else {
        this.dirtyLegacyDeletes.add(id);
      }
      return;
    }

    const nextEntrySize = id.length + cbor.byteLength + 8;

    // Update in place if already in a chunk and it still fits.
    if (prevChunk !== undefined && prevChunk >= 0) {
      const currentSize = this.chunkSizes.get(prevChunk) ?? 0;
      if (currentSize - prevEntrySize + nextEntrySize <= MAX_CHUNK_BYTES) {
        this.objectsMap.set(id, cbor);
        this.chunkSizes.set(prevChunk, currentSize - prevEntrySize + nextEntrySize);
        this.dirtyChunks.add(prevChunk);
        return;
      }
      // Outgrew current chunk: detach so it lands in a fresh chunk.
      this.chunkMembers.get(prevChunk)?.delete(id);
      this.chunkSizes.set(prevChunk, Math.max(0, currentSize - prevEntrySize));
      this.dirtyChunks.add(prevChunk);
    } else if (prevChunk === -1) {
      // Moving out of legacy `objects` table into `object_chunks`.
      this.dirtyLegacyDeletes.add(id);
    }

    // Place into activeChunkId or allocate a new chunk.
    let targetChunk = this.activeChunkId;
    const targetMembers = targetChunk > 0 ? this.chunkMembers.get(targetChunk) : undefined;
    const targetSize = targetChunk > 0 ? (this.chunkSizes.get(targetChunk) ?? 0) : 0;
    if (
      targetChunk === 0 ||
      !targetMembers ||
      targetMembers.size >= MAX_OBJECTS_PER_CHUNK ||
      (targetMembers.size > 0 && targetSize + nextEntrySize > MAX_CHUNK_BYTES)
    ) {
      targetChunk = this.nextChunkId++;
      this.activeChunkId = targetChunk;
      this.chunkMembers.set(targetChunk, new Set());
      this.chunkSizes.set(targetChunk, 0);
    }

    this.objectsMap.set(id, cbor);
    this.chunkOfObject.set(id, targetChunk);
    this.chunkMembers.get(targetChunk)!.add(id);
    this.chunkSizes.set(targetChunk, (this.chunkSizes.get(targetChunk) ?? 0) + nextEntrySize);
    this.dirtyChunks.add(targetChunk);
  }

  private writeDirtyChunksAndLegacy(): void {
    for (const chunkId of this.dirtyChunks) {
      const members = this.chunkMembers.get(chunkId);
      if (!members || members.size === 0) {
        this.sql.exec("DELETE FROM object_chunks WHERE chunk_id = ?", chunkId);
        this.chunkMembers.delete(chunkId);
        this.chunkSizes.delete(chunkId);
        if (this.activeChunkId === chunkId) this.activeChunkId = 0;
        continue;
      }
      const entries: Array<[string, Uint8Array]> = [];
      for (const id of members) {
        const cbor = this.objectsMap.get(id);
        if (cbor) entries.push([id, cbor]);
      }
      this.sql.exec(
        "INSERT OR REPLACE INTO object_chunks (chunk_id, cbor) VALUES (?, ?)",
        chunkId,
        encodeObjectChunk(entries),
      );
    }
    this.dirtyChunks.clear();

    if (this.dirtyLegacyDeletes.size > 0 && this.hasLegacyObjectsTable) {
      for (const id of this.dirtyLegacyDeletes) {
        this.sql.exec("DELETE FROM objects WHERE id = ?", id);
      }
    }
    this.dirtyLegacyDeletes.clear();
  }

  private cancelFlushTimer(): void {
    if (this.flushTimer !== null) {
      clearTimeout(this.flushTimer);
      this.flushTimer = null;
    }
  }

  private scheduleFlush(): void {
    if (this.flushTimer !== null || this.pendingOps.length === 0) return;
    if (this.flushDelayMs <= 0) {
      const p = this.flushPendingOps();
      this.ctx.waitUntil?.(p);
      return;
    }
    this.flushTimer = setTimeout(() => {
      this.flushTimer = null;
      const p = this.flushPendingOps().catch(() => {});
      this.ctx.waitUntil?.(p);
    }, this.flushDelayMs);
  }

  public async flushPendingOps(): Promise<void> {
    this.cancelFlushTimer();
    if (this.flushPromise) {
      await this.flushPromise;
      if (this.pendingOps.length === 0 && this.dirtyChunks.size === 0 && this.dirtyLegacyDeletes.size === 0 && !this.dirtyStyle && !this.dirtyTitle) {
        return;
      }
    }

    const work = this.performFlush();
    this.flushPromise = work;
    this.ctx.waitUntil?.(work.catch(() => {}));
    try {
      await work;
    } finally {
      if (this.flushPromise === work) {
        this.flushPromise = null;
      }
    }
  }

  private async performFlush(): Promise<void> {
    this.ensureSchema();
    const batch = this.pendingOps;
    const styleDirty = this.dirtyStyle;
    const titleDirty = this.dirtyTitle;
    const hasChunks = this.dirtyChunks.size > 0 || this.dirtyLegacyDeletes.size > 0;
    if (batch.length === 0 && !hasChunks && !styleDirty && !titleDirty) return;

    this.pendingOps = [];
    this.pendingBatchBytes = 0;
    this.dirtyStyle = false;
    this.dirtyTitle = false;

    const now = this.nowFn();

    // Commit objects, metadata, and batched op row together.
    this.writeDirtyChunksAndLegacy();

    if (styleDirty) {
      const styleBytes = this.metaCache.get("style") ?? new Uint8Array(0);
      this.sql.exec("INSERT OR REPLACE INTO room_meta (key, value) VALUES (?, ?)", "style", styleBytes);
    }
    let committedTitle: string | null = null;
    if (titleDirty) {
      const titleBytes = this.metaCache.get("title") ?? textEncoder.encode("Live Room");
      this.sql.exec("INSERT OR REPLACE INTO room_meta (key, value) VALUES (?, ?)", "title", titleBytes);
      committedTitle = textDecoder.decode(titleBytes);
    }

    if (batch.length > 0) {
      const entries = batch.map((b) => b.entry);
      const lastEntry = entries[entries.length - 1]!;
      const payload = encodeOpBatchPayload(entries);
      this.sql.exec(
        "INSERT INTO ops (seq, user_id, payload, ts) VALUES (?, ?, ?, ?)",
        lastEntry.seq,
        lastEntry.userId,
        payload,
        now,
      );
      this.opsRowCount += 1;

      if (this.opsRowCount > MAX_OPS_ROWS_BEFORE_PRUNE) {
        this.pruneOldOpRows();
      }
    }

    await this.touchIdleAlarm(now);

    if (committedTitle !== null) {
      const code = this.getMetaText("code") ?? "";
      const hostUserId = this.getMetaText("host_user_id") ?? "";
      await this.notifyUserRooms("PATCH", hostUserId, code, { title: committedTitle });
    }

    // Only after SQLite commit succeeds, send acks so clients may safely drop from their outbox.
    for (const item of batch) {
      this.sendTo(item.senderWs, {
        t: "ack",
        clientOpId: item.entry.clientOpId,
        seq: item.entry.seq,
      });
    }
  }

  private pruneOldOpRows(): void {
    const rows = this.sql
      .exec("SELECT seq, user_id, payload FROM ops ORDER BY seq DESC")
      .toArray();
    let keptOps = 0;
    let cutoffSeq: number | null = null;
    for (const row of rows) {
      if (keptOps >= MAX_RETAINED_OPS) {
        cutoffSeq = Number(row.seq);
        break;
      }
      const entries = decodeStoredOpRow(Number(row.seq), String(row.user_id), toBytes(row.payload));
      keptOps += entries.length;
    }
    if (cutoffSeq !== null) {
      this.sql.exec("DELETE FROM ops WHERE seq <= ?", cutoffSeq);
      const countRow = this.sql.exec("SELECT COUNT(*) AS cnt FROM ops").toArray()[0];
      this.opsRowCount = Number(countRow?.cnt ?? 0);
    }
  }

  private totalAssetBytes(): number {
    const row = this.sql.exec("SELECT COALESCE(SUM(size), 0) AS total FROM assets").toArray()[0];
    return Number(row?.total ?? 0);
  }

  private activePeers(): LivePeerInfo[] {
    const peers: LivePeerInfo[] = [];
    for (const ws of this.ctx.getWebSockets()) {
      const att = ws.deserializeAttachment() as PeerAttachment | null;
      if (!att || att.replaced) continue;
      peers.push(this.peerInfo(att));
    }
    return peers;
  }

  private sendTo(ws: WebSocketLike, msg: ServerMessage): void {
    try {
      ws.send(encodeServerMessage(msg));
    } catch {
      // Socket may already be closed.
    }
  }

  private broadcast(msg: ServerMessage, excludeWs?: WebSocketLike): void {
    const encoded = encodeServerMessage(msg);
    for (const ws of this.ctx.getWebSockets()) {
      if (ws === excludeWs) continue;
      const att = ws.deserializeAttachment() as PeerAttachment | null;
      if (!att || att.replaced) continue;
      try {
        ws.send(encoded);
      } catch {
        // Ignore broken sockets; close handler will clean up.
      }
    }
  }

  private async touchIdleAlarm(now: number, force = false): Promise<number> {
    if (!force) {
      const lastActive = this.getMetaInt("last_active_at", 0);
      const existingExpires = this.getMetaInt("expires_at", 0);
      if (existingExpires > now && now - lastActive < 15 * 60 * 1000) {
        return existingExpires;
      }
    }
    const limits = getLimits(this.env);
    const hasPeers = this.activePeers().length > 0;
    const ttl = hasPeers ? limits.roomIdleTtlMs : limits.roomEmptyIdleTtlMs;
    const expiresAt = now + ttl;
    this.setMetaText("last_active_at", String(now));
    this.setMetaText("expires_at", String(expiresAt));
    await this.ctx.storage.setAlarm(expiresAt);
    return expiresAt;
  }

  private async notifyUserRooms(
    method: "PATCH" | "DELETE",
    hostUserId: string,
    code: string,
    payload?: Record<string, unknown>,
  ): Promise<void> {
    if (!this.env.USER_ROOMS || !hostUserId || !code) return;
    try {
      const id = this.env.USER_ROOMS.idFromName(hostUserId);
      const stub = this.env.USER_ROOMS.get(id);
      await stub.fetch(`https://user-rooms.internal/rooms/${encodeURIComponent(code)}`, {
        method,
        headers: payload ? { "Content-Type": "application/json" } : undefined,
        body: payload ? JSON.stringify(payload) : undefined,
      });
    } catch {
      // Best-effort sync with UserRooms DO.
    }
  }

  private rejectWsWithCode(code: number, reason: string): Response {
    const [client, server] = this.createWsPair();
    this.ctx.acceptWebSocket(server);
    server.serializeAttachment({ replaced: true });
    try {
      server.close(code, reason);
    } catch {
      // Ignore close errors.
    }
    return this.createUpgradeRes(client);
  }

  private async endRoom(reason: "host_ended" | "expired"): Promise<{ assetGraceUntil: number }> {
    await this.flushPendingOps();
    const now = this.nowFn();
    if (this.isEnded()) {
      return { assetGraceUntil: this.getMetaInt("asset_grace_until", now) };
    }
    const limits = getLimits(this.env);
    const assetGraceUntil = now + limits.roomAssetGraceMs;
    const code = this.getMetaText("code") ?? "";
    const hostUserId = this.getMetaText("host_user_id") ?? "";

    this.setMetaText("ended", "1");
    this.setMetaText("cleanup_phase", "grace");
    this.setMetaText("asset_grace_until", String(assetGraceUntil));

    this.broadcast({
      t: "room_ended",
      reason,
      assetGraceUntil,
    });

    for (const ws of this.ctx.getWebSockets()) {
      const att = ws.deserializeAttachment() as PeerAttachment | null;
      if (att) {
        const { locks: _unused, ...rest } = att;
        void _unused;
        ws.serializeAttachment({ ...rest, replaced: true });
      }
      try {
        ws.close(1000, reason === "host_ended" ? "Room ended by host" : "Room expired");
      } catch {
        // Ignore close errors.
      }
    }

    await this.ctx.storage.setAlarm(assetGraceUntil);
    await this.notifyUserRooms("DELETE", hostUserId, code);
    return { assetGraceUntil };
  }

  async fetch(request: Request): Promise<Response> {
    this.ensureSchema();
    const url = new URL(request.url);
    const now = this.nowFn();
    const limits = getLimits(this.env);

    // 1. Initialize room (POST /init)
    if (request.method === "POST" && url.pathname === "/init") {
      if (this.isInitialized()) {
        return Response.json(
          { error: { code: "conflict", message: "Room code collision" } },
          { status: 409 },
        );
      }
      const body = (await request.json()) as {
        code: string;
        hostUserId: string;
        title: string;
        styleB64?: string;
        readOnly: boolean;
        seeded: boolean;
      };
      const styleBytes = body.styleB64 ? fromBase64(body.styleB64) : new Uint8Array(0);
      if (styleBytes.byteLength > MAX_STYLE_BYTES) {
        return Response.json(
          { error: { code: "too_large", message: "Style payload too large" } },
          { status: 413 },
        );
      }
      const expiresAt = now + limits.roomIdleTtlMs;
      this.setMetaText("code", body.code);
      this.setMetaText("host_user_id", body.hostUserId);
      this.setMetaText("title", body.title);
      this.setMetaBytes("style", styleBytes);
      this.setMetaText("read_only", body.readOnly ? "1" : "0");
      this.setMetaText("locked", "0");
      this.setMetaText("ended", "0");
      this.setMetaText("seeded", body.seeded ? "0" : "1");
      this.setMetaText("created_at", String(now));
      this.setMetaText("last_active_at", String(now));
      this.setMetaText("expires_at", String(expiresAt));
      this.setMetaText("cleanup_phase", "active");
      this.recordMember(body.hostUserId, now);
      await this.ctx.storage.setAlarm(expiresAt);

      return Response.json(
        {
          code: body.code,
          hostUserId: body.hostUserId,
          title: body.title,
          readOnly: body.readOnly,
          createdAt: now,
          expiresAt,
        },
        { status: 201 },
      );
    }

    // 2. Seed initial board state once (POST /seed)
    if (request.method === "POST" && url.pathname === "/seed") {
      if (!this.isInitialized() || this.isEnded()) {
        return Response.json(
          { error: { code: "not_found", message: "Room not found" } },
          { status: 404 },
        );
      }
      const body = (await request.json()) as {
        userId: string;
        title?: string;
        styleB64?: string;
        objects: Array<{ id: string; cborB64: string }>;
        assets?: LiveAssetMeta[];
      };
      if (body.userId !== this.getMetaText("host_user_id")) {
        return Response.json(
          { error: { code: "forbidden", message: "Only the host can seed the room" } },
          { status: 403 },
        );
      }
      if (this.getMetaText("seeded") === "1") {
        return Response.json(
          { error: { code: "conflict", message: "Room has already been seeded" } },
          { status: 409 },
        );
      }
      if (body.objects.length > MAX_SEED_OBJECTS) {
        return Response.json(
          { error: { code: "too_large", message: "Too many seed objects" } },
          { status: 413 },
        );
      }

      const code = this.getMetaText("code")!;
      const assets = body.assets ?? [];
      if (assets.length > MAX_ASSETS_PER_BOARD) {
        return Response.json(
          { error: { code: "too_large", message: "Too many assets" } },
          { status: 413 },
        );
      }

      let totalBytes = this.totalAssetBytes();
      for (const a of assets) {
        if (!SHA256_HEX_RE.test(a.hash) || !ALLOWED_ASSET_MIMES.has(a.mime) || a.size <= 0) {
          return Response.json(
            { error: { code: "invalid_data", message: "Invalid seed asset metadata" } },
            { status: 400 },
          );
        }
        if (a.size > limits.maxAssetBytes) {
          return Response.json(
            { error: { code: "too_large", message: "Asset exceeds maximum size" } },
            { status: 413 },
          );
        }
        const exists = this.sql
          .exec("SELECT 1 AS ok FROM assets WHERE hash = ?", a.hash)
          .toArray().length > 0;
        if (!exists) totalBytes += a.size;
      }
      if (totalBytes > limits.maxBoardBytes) {
        return Response.json(
          { error: { code: "too_large", message: "Room assets exceed size cap" } },
          { status: 413 },
        );
      }

      if (body.title !== undefined && body.title.trim().length > 0) {
        const cleanTitle = body.title.trim().slice(0, MAX_TITLE_CHARS);
        this.setMetaText("title", cleanTitle);
        await this.notifyUserRooms("PATCH", body.userId, code, { title: cleanTitle });
      }
      if (body.styleB64 !== undefined) {
        const styleBytes = fromBase64(body.styleB64);
        if (styleBytes.byteLength > MAX_STYLE_BYTES) {
          return Response.json(
            { error: { code: "too_large", message: "Style payload too large" } },
            { status: 413 },
          );
        }
        this.setMetaBytes("style", styleBytes);
      }

      this.ensureObjectsLoaded();
      for (const obj of body.objects) {
        const cbor = fromBase64(obj.cborB64);
        if (cbor.byteLength === 0 || cbor.byteLength > MAX_OBJECT_CBOR_BYTES) {
          return Response.json(
            { error: { code: "invalid_data", message: "Invalid object CBOR size" } },
            { status: 400 },
          );
        }
        this.applyObjectMutation(obj.id, cbor);
      }
      this.writeDirtyChunksAndLegacy();

      for (const a of assets) {
        const s3Key = `live/${code}/assets/${a.hash}`;
        this.sql.exec(
          "INSERT OR REPLACE INTO assets (hash, mime, size, s3_key) VALUES (?, ?, ?, ?)",
          a.hash,
          a.mime,
          a.size,
          s3Key,
        );
      }
      this.setMetaText("seeded", "1");
      await this.touchIdleAlarm(now, true);
      return Response.json({ ok: true, objectCount: body.objects.length, assetCount: assets.length });
    }

    // 3. Host end room via HTTP (POST /end)
    if (request.method === "POST" && url.pathname === "/end") {
      if (!this.isInitialized()) {
        return Response.json(
          { error: { code: "not_found", message: "Room not found" } },
          { status: 404 },
        );
      }
      const body = (await request.json()) as { userId: string };
      if (body.userId !== this.getMetaText("host_user_id")) {
        return Response.json(
          { error: { code: "forbidden", message: "Only the host can end the room" } },
          { status: 403 },
        );
      }
      const { assetGraceUntil } = await this.endRoom("host_ended");
      return Response.json({ ok: true, assetGraceUntil });
    }

    // 4. Asset prepare (POST /assets/prepare)
    if (request.method === "POST" && url.pathname === "/assets/prepare") {
      if (!this.isInitialized() || this.isEnded()) {
        return Response.json(
          { error: { code: "not_found", message: "Room not found" } },
          { status: 404 },
        );
      }
      const body = (await request.json()) as {
        userId: string;
        hash: string;
        mime: string;
        size: number;
      };
      if (this.isBanned(body.userId) || !this.isMember(body.userId)) {
        return Response.json(
          { error: { code: "forbidden", message: "Not a member of this room" } },
          { status: 403 },
        );
      }
      if (!this.canEdit(body.userId)) {
        return Response.json(
          { error: { code: "forbidden", message: "You can only view this room" } },
          { status: 403 },
        );
      }
      if (!SHA256_HEX_RE.test(body.hash) || !ALLOWED_ASSET_MIMES.has(body.mime) || body.size <= 0) {
        return Response.json(
          { error: { code: "invalid_data", message: "Invalid asset parameters" } },
          { status: 400 },
        );
      }
      if (body.size > limits.maxAssetBytes) {
        return Response.json(
          { error: { code: "too_large", message: "Asset exceeds maximum allowed size" } },
          { status: 413 },
        );
      }
      const existing = this.sql
        .exec("SELECT hash, mime, size FROM assets WHERE hash = ?", body.hash)
        .toArray()[0];
      if (existing) {
        return Response.json({ alreadyUploaded: true, uploadUrl: null });
      }
      const countRow = this.sql.exec("SELECT COUNT(*) AS cnt FROM assets").toArray()[0];
      if (Number(countRow?.cnt ?? 0) >= MAX_ASSETS_PER_BOARD) {
        return Response.json(
          { error: { code: "too_large", message: "Room asset limit reached" } },
          { status: 413 },
        );
      }
      if (this.totalAssetBytes() + body.size > limits.maxBoardBytes) {
        return Response.json(
          { error: { code: "too_large", message: "Room total asset size limit exceeded" } },
          { status: 413 },
        );
      }

      const code = this.getMetaText("code")!;
      const s3Key = `live/${code}/assets/${body.hash}`;
      const store = this.getStore(this.env);
      const uploadUrl = await store.presignPut(s3Key, body.mime, body.size, limits.presignTtlSeconds);
      return Response.json({ alreadyUploaded: false, uploadUrl, s3Key });
    }

    // 5. Asset commit (POST /assets/commit)
    if (request.method === "POST" && url.pathname === "/assets/commit") {
      if (!this.isInitialized() || this.isEnded()) {
        return Response.json(
          { error: { code: "not_found", message: "Room not found" } },
          { status: 404 },
        );
      }
      const body = (await request.json()) as {
        userId: string;
        hash: string;
        mime: string;
        size: number;
      };
      if (this.isBanned(body.userId) || !this.isMember(body.userId)) {
        return Response.json(
          { error: { code: "forbidden", message: "Not a member of this room" } },
          { status: 403 },
        );
      }
      if (!this.canEdit(body.userId)) {
        return Response.json(
          { error: { code: "forbidden", message: "You can only view this room" } },
          { status: 403 },
        );
      }
      if (!SHA256_HEX_RE.test(body.hash) || !ALLOWED_ASSET_MIMES.has(body.mime) || body.size <= 0) {
        return Response.json(
          { error: { code: "invalid_data", message: "Invalid asset parameters" } },
          { status: 400 },
        );
      }
      const code = this.getMetaText("code")!;
      const s3Key = `live/${code}/assets/${body.hash}`;
      const store = this.getStore(this.env);
      const head = await store.head(s3Key);
      if (!head) {
        return Response.json(
          { error: { code: "not_found", message: "Uploaded asset not found in storage" } },
          { status: 404 },
        );
      }
      if (head.contentLength !== body.size || head.contentLength > limits.maxAssetBytes) {
        return Response.json(
          { error: { code: "invalid_data", message: "Uploaded asset size mismatch" } },
          { status: 400 },
        );
      }
      const alreadyExists =
        this.sql.exec("SELECT 1 AS ok FROM assets WHERE hash = ?", body.hash).toArray().length > 0;
      if (!alreadyExists && this.totalAssetBytes() + head.contentLength > limits.maxBoardBytes) {
        return Response.json(
          { error: { code: "too_large", message: "Room total asset size limit exceeded" } },
          { status: 413 },
        );
      }

      this.sql.exec(
        "INSERT OR REPLACE INTO assets (hash, mime, size, s3_key) VALUES (?, ?, ?, ?)",
        body.hash,
        body.mime,
        head.contentLength,
        s3Key,
      );
      const committedAsset: LiveAssetMeta = {
        hash: body.hash,
        mime: body.mime,
        size: head.contentLength,
      };
      this.broadcast({ t: "asset_ready", asset: committedAsset });
      return Response.json({
        ok: true,
        asset: committedAsset,
      });
    }

    // 6. Asset download presign (GET /assets/:hash) — works while active AND during 10-min post-end grace window
    const assetMatch = /^\/assets\/([0-9a-f]{64})$/.exec(url.pathname);
    if (request.method === "GET" && assetMatch && assetMatch[1]) {
      if (!this.isInitialized()) {
        return Response.json(
          { error: { code: "not_found", message: "Room not found" } },
          { status: 404 },
        );
      }
      if (this.isEnded()) {
        const graceUntil = this.getMetaInt("asset_grace_until", 0);
        if (now > graceUntil) {
          return Response.json(
            { error: { code: "not_found", message: "Room assets have expired" } },
            { status: 404 },
          );
        }
      }
      const userId = request.headers.get("x-wb-user-id") ?? "";
      if (!userId || this.isBanned(userId) || !this.isMember(userId)) {
        return Response.json(
          { error: { code: "forbidden", message: "Access denied" } },
          { status: 403 },
        );
      }
      const hash = assetMatch[1];
      const row = this.sql
        .exec("SELECT hash, mime, size, s3_key FROM assets WHERE hash = ?", hash)
        .toArray()[0];
      if (!row) {
        return Response.json(
          { error: { code: "not_found", message: "Asset not found" } },
          { status: 404 },
        );
      }
      const store = this.getStore(this.env);
      const downloadUrl = await store.presignGet(String(row.s3_key), limits.presignTtlSeconds);
      return Response.json({
        hash: String(row.hash),
        mime: String(row.mime),
        size: Number(row.size),
        downloadUrl,
      });
    }

    // 7. WebSocket upgrade (GET /ws)
    if (request.method === "GET" && url.pathname === "/ws") {
      if (request.headers.get("upgrade")?.toLowerCase() !== "websocket") {
        return Response.json(
          { error: { code: "invalid_data", message: "Expected WebSocket upgrade" } },
          { status: 426 },
        );
      }

      if (!this.isInitialized() || this.isEnded()) {
        return this.rejectWsWithCode(LIVE_CLOSE_CODES.NOT_FOUND, "Room not found or has ended");
      }

      const userId = request.headers.get("x-wb-user-id") ?? "";
      const displayName = request.headers.get("x-wb-display-name") || "Whiteboard User";
      const avatarUrl = request.headers.get("x-wb-avatar-url") ?? "";
      if (!userId) {
        return this.rejectWsWithCode(LIVE_CLOSE_CODES.UNAUTHORIZED, "Missing user identity");
      }

      const hostUserId = this.getMetaText("host_user_id")!;
      const isHost = userId === hostUserId;

      if (this.isBanned(userId)) {
        return this.rejectWsWithCode(LIVE_CLOSE_CODES.FORBIDDEN, "The host banned you from this room.");
      }
      if (this.isLocked() && !isHost) {
        return this.rejectWsWithCode(LIVE_CLOSE_CODES.FORBIDDEN, "This room is locked");
      }

      // Check existing connections for single-device replacement and peer cap
      const existingSockets = this.ctx.getWebSockets();
      let replacedSocket: WebSocketLike | null = null;
      let existingColor: number | null = null;
      let transferredLocks: Record<string, number> | undefined;
      const usedColors = new Set<number>();
      let activePeerCount = 0;

      for (const ws of existingSockets) {
        const att = ws.deserializeAttachment() as PeerAttachment | null;
        if (!att || att.replaced) continue;
        if (att.userId === userId) {
          replacedSocket = ws;
          existingColor = att.color;
          const pruned = this.pruneLockMap(att.locks, now).next;
          if (Object.keys(pruned).length > 0) {
            transferredLocks = pruned;
          }
        } else {
          usedColors.add(att.color);
          activePeerCount++;
        }
      }

      if (!replacedSocket && activePeerCount >= limits.maxRoomPeers) {
        return this.rejectWsWithCode(LIVE_CLOSE_CODES.ROOM_FULL, "Room is full");
      }

      // Flush any buffered ops before sending the welcome snapshot / catch-up ops.
      await this.flushPendingOps();

      // Replace previous connection of the same user cleanly (single-device per userId)
      if (replacedSocket) {
        const prevAtt = replacedSocket.deserializeAttachment() as PeerAttachment | null;
        if (prevAtt) {
          const { locks: _unused, ...rest } = prevAtt;
          void _unused;
          replacedSocket.serializeAttachment({ ...rest, replaced: true });
        }
        try {
          replacedSocket.close(LIVE_CLOSE_CODES.REPLACED, "Opened on another device");
        } catch {
          // Ignore close errors.
        }
      }

      const [client, server] = this.createWsPair();
      const color = existingColor ?? pickPeerColor(userId, usedColors);
      const sessionId = generateSessionId();
      const attachment: PeerAttachment = {
        sessionId,
        userId,
        displayName,
        avatarUrl,
        color,
        isHost,
        ...(transferredLocks ? { locks: transferredLocks } : {}),
      };
      this.ctx.acceptWebSocket(server);
      this.serializePeerAttachment(server, attachment);
      this.recordMember(userId, now);

      const sinceSeqParam = url.searchParams.get("sinceSeq");
      const sinceSeq =
        sinceSeqParam !== null && /^\d+$/.test(sinceSeqParam)
          ? Number.parseInt(sinceSeqParam, 10)
          : null;

      this.ensureOpsLoaded();
      const welcome = this.buildWelcomeMessage(attachment, sinceSeq, this.lastSeq, now);
      this.sendTo(server, welcome);
      this.sendBanListToHost(server, attachment);

      if (!replacedSocket) {
        this.broadcast(
          {
            t: "presence",
            event: "joined",
            peer: this.peerInfo(attachment),
          },
          server,
        );
      }

      await this.touchIdleAlarm(now, true);

      return this.createUpgradeRes(client);
    }

    return Response.json({ error: { code: "not_found", message: "Not found" } }, { status: 404 });
  }

  private buildWelcomeMessage(
    att: PeerAttachment,
    sinceSeq: number | null,
    lastSeq: number,
    now: number,
  ): Extract<ServerMessage, { t: "welcome" }> {
    const code = this.getMetaText("code") ?? "";
    const hostUserId = this.getMetaText("host_user_id") ?? "";
    const title = this.getMetaText("title") ?? "Live Room";
    const style = this.getMetaBytes("style") ?? new Uint8Array(0);
    const readOnly = this.isReadOnly();
    const locked = this.isLocked();
    const peers = this.activePeers();
    const locks = this.listActiveLocks(now);
    const assets = this.listAssets();

    // Determine whether incremental catch-up via ops[] is valid
    let canCatchUp = false;
    let ops: LiveOpEntry[] = [];
    if (sinceSeq !== null && sinceSeq <= lastSeq) {
      if (sinceSeq === lastSeq) {
        canCatchUp = true;
        ops = [];
      } else {
        const rows = this.sql
          .exec("SELECT seq, user_id, payload FROM ops ORDER BY seq ASC")
          .toArray();
        const unpacked: LiveBatchedOpEntry[] = [];
        for (const r of rows) {
          const batchEntries = decodeStoredOpRow(
            Number(r.seq),
            String(r.user_id),
            toBytes(r.payload),
          );
          for (const e of batchEntries) unpacked.push(e);
        }
        unpacked.sort((a, b) => a.seq - b.seq);
        const minSeq = unpacked.length > 0 ? unpacked[0]!.seq : null;
        if (minSeq !== null && sinceSeq + 1 >= minSeq) {
          ops = unpacked
            .filter((e) => e.seq > sinceSeq)
            .map(({ clientOpId: _unused, ...entry }) => {
              void _unused;
              return entry;
            });
          canCatchUp = true;
        }
      }
    }

    if (canCatchUp) {
      return {
        t: "welcome",
        code,
        sessionId: att.sessionId,
        userId: att.userId,
        hostUserId,
        color: att.color,
        seq: lastSeq,
        title,
        style,
        readOnly,
        locked,
        peers,
        locks,
        assets,
        catchUp: true,
        ops,
      };
    }

    return {
      t: "welcome",
      code,
      sessionId: att.sessionId,
      userId: att.userId,
      hostUserId,
      color: att.color,
      seq: lastSeq,
      title,
      style,
      readOnly,
      locked,
      peers,
      locks,
      assets,
      catchUp: false,
      objects: this.listObjects(),
    };
  }

  async webSocketMessage(ws: WebSocketLike, rawMessage: ArrayBuffer | string): Promise<void> {
    this.ensureSchema();
    const att = ws.deserializeAttachment() as PeerAttachment | null;
    if (!att || att.replaced) return;

    if (typeof rawMessage === "string") {
      this.sendTo(ws, {
        t: "error",
        code: "invalid_data",
        message: "Binary CBOR frames are required",
      });
      return;
    }

    const limits = getLimits(this.env);
    let msg;
    try {
      msg = decodeClientMessage(rawMessage, limits.maxWsMsgBytes);
    } catch (err) {
      const pe = err instanceof ProtocolError ? err : new ProtocolError("Invalid message");
      this.sendTo(ws, {
        t: "error",
        code: pe.code,
        message: pe.message,
        ...(pe.clientOpId ? { clientOpId: pe.clientOpId } : {}),
      });
      return;
    }

    const now = this.nowFn();

    if (msg.t === "ping") {
      this.sendTo(ws, { t: "pong", ts: msg.ts });
      return;
    }

    if (this.isEnded()) {
      this.sendTo(ws, {
        t: "error",
        code: "forbidden",
        message: "Room has ended",
        ...(msg.t === "op" ? { clientOpId: msg.clientOpId } : {}),
      });
      return;
    }

    switch (msg.t) {
      case "hello": {
        await this.flushPendingOps();
        this.ensureOpsLoaded();
        const welcome = this.buildWelcomeMessage(
          att,
          msg.sinceSeq !== undefined ? msg.sinceSeq : null,
          this.lastSeq,
          now,
        );
        this.sendTo(ws, welcome);
        this.sendBanListToHost(ws, att);
        return;
      }

      case "live_ink": {
        if (!this.canEdit(att.userId)) return;
        this.broadcast({ ...msg, userId: att.userId }, ws);
        return;
      }

      case "live_preview": {
        if (!this.canEdit(att.userId)) return;
        this.broadcast({ ...msg, userId: att.userId }, ws);
        return;
      }

      case "cursor": {
        this.broadcast(
          {
            t: "cursor",
            userId: att.userId,
            x: msg.x,
            y: msg.y,
            tool: msg.tool,
            ...(msg.path ? { path: msg.path } : {}),
          },
          ws,
        );
        return;
      }

      case "lock_acquire": {
        if (!this.canEdit(att.userId)) {
          this.sendTo(ws, {
            t: "lock_state",
            objectId: msg.objectId,
            ownerUserId: "",
            ownerName: "",
            granted: false,
            expiresAt: 0,
          });
          return;
        }
        const existing = this.findActiveLock(msg.objectId, now);
        if (existing && existing.ownerUserId !== att.userId) {
          this.sendTo(ws, {
            t: "lock_state",
            objectId: msg.objectId,
            ownerUserId: existing.ownerUserId,
            ownerName: existing.ownerName,
            granted: false,
            expiresAt: existing.expiresAt,
          });
          return;
        }
        const expiresAt = now + LOCK_TTL_MS;
        const { next } = this.pruneLockMap(att.locks, now);
        next[msg.objectId] = expiresAt;
        this.serializePeerAttachment(ws, { ...att, locks: next });
        this.broadcast({
          t: "lock_state",
          objectId: msg.objectId,
          ownerUserId: att.userId,
          ownerName: att.displayName,
          granted: true,
          expiresAt,
        });
        return;
      }

      case "lock_release": {
        if (!att.locks) return;
        const { next } = this.pruneLockMap(att.locks, now);
        if (msg.objectId in next) {
          delete next[msg.objectId];
          this.serializePeerAttachment(ws, { ...att, locks: next });
          this.broadcast({
            t: "lock_state",
            objectId: msg.objectId,
            ownerUserId: "",
            ownerName: "",
            granted: false,
            expiresAt: 0,
          });
        }
        return;
      }

      case "op": {
        if (!this.canEdit(att.userId)) {
          this.sendTo(ws, {
            t: "error",
            code: "forbidden",
            message: "You can only view this room",
            clientOpId: msg.clientOpId,
          });
          return;
        }

        // Idempotent clientOpId dedup across committed ops and buffered pending ops
        const dupSeq = this.lookupClientOp(att.userId, msg.clientOpId);
        if (dupSeq !== undefined) {
          const stillPending = this.pendingOps.some(
            (p) => p.entry.userId === att.userId && p.entry.clientOpId === msg.clientOpId,
          );
          if (!stillPending) {
            this.sendTo(ws, {
              t: "ack",
              clientOpId: msg.clientOpId,
              seq: dupSeq,
            });
          }
          return;
        }

        // Soft-lock guard (attachment-based, 0 SQLite queries)
        for (const ch of msg.changes) {
          const lock = this.findActiveLock(ch.id, now);
          if (lock && lock.ownerUserId !== att.userId) {
            this.sendTo(ws, {
              t: "error",
              code: "conflict",
              message: `${lock.ownerName} is editing this item`,
              clientOpId: msg.clientOpId,
            });
            return;
          }
        }

        // Apply in-memory mutations immediately
        let approxBytes = 64;
        for (const ch of msg.changes) {
          this.applyObjectMutation(ch.id, ch.cbor);
          approxBytes += ch.id.length + (ch.cbor ? ch.cbor.byteLength : 0) + 16;
        }

        if (msg.style !== undefined) {
          this.ensureMetaLoaded();
          this.metaCache.set("style", msg.style);
          this.dirtyStyle = true;
          approxBytes += msg.style.byteLength + 16;
        }
        if (msg.title !== undefined) {
          this.ensureMetaLoaded();
          this.metaCache.set("title", textEncoder.encode(msg.title));
          this.dirtyTitle = true;
          approxBytes += msg.title.length + 16;
        }

        const nextSeq = ++this.lastSeq;
        this.rememberClientOp(att.userId, msg.clientOpId, nextSeq);

        const entry: LiveBatchedOpEntry = {
          seq: nextSeq,
          userId: att.userId,
          clientOpId: msg.clientOpId,
          changes: msg.changes,
          ...(msg.style !== undefined ? { style: msg.style } : {}),
          ...(msg.title !== undefined ? { title: msg.title } : {}),
          ...(msg.addedAssets && msg.addedAssets.length > 0
            ? { addedAssets: msg.addedAssets }
            : {}),
        };

        this.pendingOps.push({ entry, senderWs: ws, approxBytes });
        this.pendingBatchBytes += approxBytes;

        // Broadcast immediately to other peers (zero visual latency)
        this.broadcast(
          {
            t: "op",
            seq: nextSeq,
            userId: att.userId,
            changes: msg.changes,
            ...(msg.style !== undefined ? { style: msg.style } : {}),
            ...(msg.title !== undefined ? { title: msg.title } : {}),
            ...(msg.addedAssets && msg.addedAssets.length > 0
              ? { addedAssets: msg.addedAssets }
              : {}),
          },
          ws,
        );

        // Hold ack until SQLite commit succeeds (flushed immediately on thresholds or title change)
        const flushNow =
          msg.title !== undefined ||
          this.pendingOps.length >= MAX_BATCH_OPS ||
          this.pendingBatchBytes >= MAX_BATCH_BYTES ||
          this.flushDelayMs <= 0;

        if (flushNow) {
          await this.flushPendingOps();
        } else {
          this.scheduleFlush();
        }
        return;
      }

      case "host_control": {
        if (!att.isHost) {
          this.sendTo(ws, {
            t: "error",
            code: "forbidden",
            message: "Only the host can perform this action",
          });
          return;
        }
        const code = this.getMetaText("code") ?? "";

        if (msg.action === "set_read_only") {
          const readOnly = Boolean(msg.value);
          this.setMetaText("read_only", readOnly ? "1" : "0");
          if (readOnly) this.releaseLocksOfViewers();
          await this.notifyUserRooms("PATCH", att.userId, code, { readOnly });
          this.broadcast({
            t: "room_settings",
            readOnly,
            locked: this.isLocked(),
            title: this.getMetaText("title") ?? "Live Room",
          });
          return;
        }

        if (msg.action === "set_locked") {
          const locked = Boolean(msg.value);
          this.setMetaText("locked", locked ? "1" : "0");
          this.broadcast({
            t: "room_settings",
            readOnly: this.isReadOnly(),
            locked,
            title: this.getMetaText("title") ?? "Live Room",
          });
          return;
        }

        if (msg.action === "set_user_read_only") {
          const targetId = msg.userId ?? "";
          if (targetId === att.userId || !this.isMember(targetId)) {
            this.sendTo(ws, {
              t: "error",
              code: "invalid_data",
              message: "This person's access cannot be changed",
            });
            return;
          }
          this.ensureAccessLoaded();
          const readOnly = Boolean(msg.value);
          if (readOnly === this.isReadOnly()) {
            // The same as everybody else: follows the room again.
            this.sql.exec("DELETE FROM user_access WHERE user_id = ?", targetId);
            this.accessCache.delete(targetId);
          } else {
            this.sql.exec(
              "INSERT OR REPLACE INTO user_access (user_id, can_edit) VALUES (?, ?)",
              targetId,
              readOnly ? 0 : 1,
            );
            this.accessCache.set(targetId, readOnly ? "view" : "edit");
          }
          if (readOnly) this.releaseLocksOfViewers();
          this.broadcast({
            t: "user_access",
            userId: targetId,
            access: this.accessOf(targetId) ?? "room",
          });
          return;
        }

        if (
          msg.action === "kick_user" ||
          msg.action === "ban_user" ||
          msg.action === "unban_user"
        ) {
          const targetId = msg.userId ?? "";
          if (!targetId || targetId === att.userId) {
            this.sendTo(ws, {
              t: "error",
              code: "invalid_data",
              message: "The host cannot be removed",
            });
            return;
          }
          if (msg.action === "kick_user") {
            this.removeUser(targetId, "The host removed you from this room. You can join again with the code.");
            return;
          }
          if (msg.action === "ban_user") {
            const name = this.activePeers().find((p) => p.userId === targetId)?.displayName ?? "";
            this.sql.exec(
              "INSERT OR REPLACE INTO banned_users (user_id, banned_at) VALUES (?, ?)",
              targetId,
              now,
            );
            this.sql.exec(
              "INSERT OR REPLACE INTO banned_names (user_id, display_name) VALUES (?, ?)",
              targetId,
              name,
            );
            this.removeUser(targetId, "The host banned you from this room.");
          } else {
            this.sql.exec("DELETE FROM banned_users WHERE user_id = ?", targetId);
            this.sql.exec("DELETE FROM banned_names WHERE user_id = ?", targetId);
          }
          this.sendTo(ws, { t: "ban_list", users: this.listBanned() });
          return;
        }

        if (msg.action === "end_room") {
          await this.endRoom("host_ended");
          return;
        }
      }
    }
  }

  async webSocketClose(ws: WebSocketLike): Promise<void> {
    this.ensureSchema();
    const att = ws.deserializeAttachment() as PeerAttachment | null;
    if (!att || att.replaced) return;

    const releasedIds = att.locks ? Object.keys(att.locks) : [];
    const { locks: _unused, ...rest } = att;
    void _unused;
    // Mark replaced so any subsequent close/error callback is a no-op
    ws.serializeAttachment({ ...rest, replaced: true });

    for (const objectId of releasedIds) {
      this.broadcast(
        {
          t: "lock_state",
          objectId,
          ownerUserId: "",
          ownerName: "",
          granted: false,
          expiresAt: 0,
        },
        ws,
      );
    }

    this.broadcast(
      {
        t: "presence",
        event: "left",
        peer: this.peerInfo(att),
      },
      ws,
    );

    await this.flushPendingOps();

    if (!this.isEnded() && this.isInitialized()) {
      const expiresAt = await this.touchIdleAlarm(this.nowFn(), true);
      const code = this.getMetaText("code") ?? "";
      const hostUserId = this.getMetaText("host_user_id") ?? "";
      await this.notifyUserRooms("PATCH", hostUserId, code, { expiresAt });
    }
  }

  async webSocketError(ws: WebSocketLike): Promise<void> {
    await this.webSocketClose(ws);
  }

  async alarm(): Promise<void> {
    this.ensureSchema();
    if (!this.isInitialized()) return;

    await this.flushPendingOps();

    const phase = this.getMetaText("cleanup_phase") ?? "active";
    if (phase === "active") {
      await this.endRoom("expired");
      return;
    }

    if (phase === "grace") {
      const code = this.getMetaText("code") ?? "";
      const hostUserId = this.getMetaText("host_user_id") ?? "";
      const rows = this.sql.exec("SELECT s3_key FROM assets").toArray();
      const keys = rows.map((r) => String(r.s3_key));
      if (keys.length > 0) {
        try {
          const store = this.getStore(this.env);
          await deleteObjectsBestEffort(store, keys);
        } catch (err) {
          console.error("Failed to purge live room assets:", code, err);
        }
      }
      await this.notifyUserRooms("DELETE", hostUserId, code);
      this.resetCaches();
      await this.ctx.storage.deleteAll();
    }
  }
}

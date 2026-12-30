import { DatabaseSync, type SQLInputValue } from "node:sqlite";
import { LiveRoom, type LiveRoomStateLike, type WebSocketLike } from "../../src/collab/LiveRoom";
import { decodeServerMessage, encodeClientMessage, type ClientMessage, type ServerMessage } from "../../src/collab/protocol";
import { UserRooms, type SqlLike } from "../../src/collab/UserRooms";
import type { Env } from "../../src/env";
import type { ObjectStore } from "../../src/storage";

export class NodeSqliteAdapter implements SqlLike {
  private db: DatabaseSync;
  rowsRead = 0;
  rowsWritten = 0;
  writeStatements = 0;
  readStatements = 0;

  constructor() {
    this.db = new DatabaseSync(":memory:");
  }

  resetCounters(): void {
    this.rowsRead = 0;
    this.rowsWritten = 0;
    this.writeStatements = 0;
    this.readStatements = 0;
  }

  exec(query: string, ...bindings: unknown[]) {
    const trimmed = query.trim();
    const stmt = this.db.prepare(trimmed);
    const params = bindings as SQLInputValue[];
    if (/^(SELECT|PRAGMA|WITH)\b/i.test(trimmed)) {
      const rows = stmt.all(...params) as Record<string, unknown>[];
      this.readStatements += 1;
      this.rowsRead += rows.length;
      return { toArray: () => rows };
    }
    const result = stmt.run(...params);
    if (!/^CREATE\b/i.test(trimmed)) {
      this.writeStatements += 1;
      this.rowsWritten += Number(result.changes ?? 0);
    }
    return { toArray: () => [] };
  }

  reset(): void {
    this.db.close();
    this.db = new DatabaseSync(":memory:");
  }
}

export class MockPeerSocket implements WebSocketLike {
  readonly sentRaw: Uint8Array[] = [];
  closed = false;
  closeCode: number | null = null;
  closeReason: string | null = null;
  private attachment: unknown = null;
  peer!: MockPeerSocket;

  send(data: ArrayBuffer | Uint8Array | string): void {
    if (this.closed) throw new Error("Socket is closed");
    if (typeof data === "string") {
      this.peer.sentRaw.push(new TextEncoder().encode(data));
    } else if (data instanceof Uint8Array) {
      this.peer.sentRaw.push(new Uint8Array(data));
    } else {
      this.peer.sentRaw.push(new Uint8Array(data));
    }
  }

  close(code = 1000, reason = ""): void {
    if (this.closed) return;
    this.closed = true;
    this.closeCode = code;
    this.closeReason = reason;
    this.peer.closed = true;
    this.peer.closeCode = code;
    this.peer.closeReason = reason;
  }

  serializeAttachment(value: unknown): void {
    this.attachment = value === undefined ? null : structuredClone(value);
  }

  deserializeAttachment(): unknown {
    return this.attachment === null ? null : structuredClone(this.attachment);
  }

  drainMessages(): ServerMessage[] {
    const msgs = this.sentRaw.map((b) => decodeServerMessage(b));
    this.sentRaw.length = 0;
    return msgs;
  }
}

export function createMockSocketPair(): [MockPeerSocket, MockPeerSocket] {
  const client = new MockPeerSocket();
  const server = new MockPeerSocket();
  client.peer = server;
  server.peer = client;
  return [client, server];
}

export class MockLiveRoomState implements LiveRoomStateLike {
  readonly sqlAdapter = new NodeSqliteAdapter();
  alarmAt: number | null = null;
  setAlarmCalls = 0;
  private sockets: MockPeerSocket[] = [];
  pendingWaits: Promise<unknown>[] = [];

  readonly storage = {
    sql: this.sqlAdapter,
    setAlarm: async (scheduledTime: number) => {
      this.alarmAt = scheduledTime;
      this.setAlarmCalls += 1;
    },
    deleteAlarm: async () => {
      this.alarmAt = null;
    },
    deleteAll: async () => {
      this.sqlAdapter.reset();
      this.alarmAt = null;
      this.sockets = [];
    },
  };

  acceptWebSocket(ws: WebSocketLike): void {
    this.sockets.push(ws as MockPeerSocket);
  }

  getWebSockets(): WebSocketLike[] {
    return this.sockets.filter((s) => !s.closed);
  }

  waitUntil(promise: Promise<unknown>): void {
    this.pendingWaits.push(promise);
  }
}

export interface LiveRoomTestHandle {
  room: LiveRoom;
  state: MockLiveRoomState;
}

export class MockLiveRoomsNamespace {
  readonly rooms = new Map<string, LiveRoomTestHandle>();
  private readonly getEnv: () => Env;
  private readonly store: ObjectStore;
  private readonly nowFn: () => number;
  private readonly flushDelayMs?: number;

  constructor(
    getEnv: () => Env,
    store: ObjectStore,
    nowFn: () => number,
    options?: { flushDelayMs?: number },
  ) {
    this.getEnv = getEnv;
    this.store = store;
    this.nowFn = nowFn;
    this.flushDelayMs = options?.flushDelayMs;
  }

  private makeRoom(state: MockLiveRoomState): LiveRoom {
    return new LiveRoom(state, this.getEnv(), {
      getStore: () => this.store,
      now: this.nowFn,
      flushDelayMs: this.flushDelayMs,
      createWebSocketPair: () => createMockSocketPair(),
      createUpgradeResponse: (client) =>
        ({
          status: 101,
          ok: true,
          headers: new Headers(),
          webSocket: client,
        }) as unknown as Response,
    });
  }

  idFromName(name: string): DurableObjectId {
    return { name, toString: () => name, equals: (o: DurableObjectId) => o.toString() === name } as DurableObjectId;
  }

  get(id: DurableObjectId): DurableObjectStub {
    const name = id.toString();
    let handle = this.rooms.get(name);
    if (!handle) {
      const state = new MockLiveRoomState();
      handle = { room: this.makeRoom(state), state };
      this.rooms.set(name, handle);
    }

    return {
      fetch: (input: RequestInfo | URL, init?: RequestInit) => {
        const req = input instanceof Request ? input : new Request(String(input), init);
        return handle!.room.fetch(req);
      },
    } as unknown as DurableObjectStub;
  }

  async sendFromClient(code: string, clientWs: MockPeerSocket, msg: ClientMessage): Promise<void> {
    const handle = this.rooms.get(code);
    if (!handle) throw new Error(`Room ${code} not found`);
    const bytes = encodeClientMessage(msg);
    const buf = bytes.buffer.slice(bytes.byteOffset, bytes.byteOffset + bytes.byteLength) as ArrayBuffer;
    await handle.room.webSocketMessage(clientWs.peer, buf);
  }

  async closeFromClient(code: string, clientWs: MockPeerSocket): Promise<void> {
    const handle = this.rooms.get(code);
    if (!handle) throw new Error(`Room ${code} not found`);
    clientWs.close(1000, "Client closed");
    await handle.room.webSocketClose(clientWs.peer);
  }

  async flush(code: string): Promise<void> {
    const handle = this.rooms.get(code);
    if (!handle) throw new Error(`Room ${code} not found`);
    await handle.room.flushPendingOps();
  }

  simulateRestart(code: string): void {
    const handle = this.rooms.get(code);
    if (!handle) throw new Error(`Room ${code} not found`);
    handle.room = this.makeRoom(handle.state);
  }

  async triggerAlarm(code: string): Promise<void> {
    const handle = this.rooms.get(code);
    if (!handle) throw new Error(`Room ${code} not found`);
    handle.state.alarmAt = null;
    await handle.room.alarm();
  }
}

export class MockUserRoomsNamespace {
  readonly instances = new Map<string, UserRooms>();
  private readonly getEnv: () => Env;
  private readonly nowFn: () => number;

  constructor(getEnv: () => Env, nowFn: () => number) {
    this.getEnv = getEnv;
    this.nowFn = nowFn;
  }

  idFromName(name: string): DurableObjectId {
    return { name, toString: () => name, equals: (o: DurableObjectId) => o.toString() === name } as DurableObjectId;
  }

  get(id: DurableObjectId): DurableObjectStub {
    const name = id.toString();
    let instance = this.instances.get(name);
    if (!instance) {
      const sql = new NodeSqliteAdapter();
      instance = new UserRooms({ storage: { sql } }, this.getEnv(), this.nowFn);
      this.instances.set(name, instance);
    }
    return {
      fetch: (input: RequestInfo | URL, init?: RequestInit) => {
        const req = input instanceof Request ? input : new Request(String(input), init);
        return instance!.fetch(req);
      },
    } as unknown as DurableObjectStub;
  }
}

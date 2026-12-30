import { beforeEach, describe, expect, it } from "vitest";
import type { AuthClaims, TokenVerifier } from "../src/auth";
import {
  decodeClientMessage,
  encodeClientMessage,
  LIVE_CLOSE_CODES,
  ProtocolError,
  type ServerMessage,
} from "../src/collab/protocol";
import type { Env } from "../src/env";
import { createApp } from "../src/index";
import { SlidingWindowRateLimiter } from "../src/rateLimit";
import { InMemoryRepo } from "./helpers/inMemoryRepo";
import { InMemoryObjectStore } from "./helpers/inMemoryStore";
import {
  MockLiveRoomsNamespace,
  MockPeerSocket,
  MockUserRoomsNamespace,
} from "./helpers/mockDurableObjects";

const USERS: Record<string, AuthClaims> = {
  alice: {
    userId: "user_alice",
    displayName: "Alice",
    email: "alice@example.com",
    avatarUrl: "https://cdn.example.com/alice.png",
  },
  bob: {
    userId: "user_bob",
    displayName: "Bob",
    email: "bob@example.com",
    avatarUrl: "https://cdn.example.com/bob.png",
  },
  carol: {
    userId: "user_carol",
    displayName: "Carol",
    email: "carol@example.com",
    avatarUrl: "https://cdn.example.com/carol.png",
  },
};

function makeHash(ch: string): string {
  return ch.repeat(64);
}

describe("Live Rooms — Protocol, UserRooms DO & LiveRoom DO", () => {
  let now: number;
  let store: InMemoryObjectStore;
  let rateLimiter: SlidingWindowRateLimiter;
  let liveRoomsNs: MockLiveRoomsNamespace;
  let userRoomsNs: MockUserRoomsNamespace;
  let env: Env;
  let app: ReturnType<typeof createApp>;
  let mongoCalled: boolean;

  beforeEach(() => {
    now = 1_700_000_000_000;
    mongoCalled = false;
    store = new InMemoryObjectStore();
    rateLimiter = new SlidingWindowRateLimiter();

    liveRoomsNs = new MockLiveRoomsNamespace(() => env, store, () => now);
    userRoomsNs = new MockUserRoomsNamespace(() => env, () => now);

    env = {
      CLERK_ISSUER: "https://clerk.example.test",
      S3_ENDPOINT: "https://s3.us-west-004.backblazeb2.com",
      S3_REGION: "us-west-004",
      S3_BUCKET: "whiteboard-test",
      MONGODB_DB: "whiteboard_test",
      MAX_BOARD_BYTES: "26214400",
      MAX_ASSET_BYTES: "15728640",
      MAX_USER_STORAGE_BYTES: "524288000",
      MAX_MEMBERS_PER_GROUP: "100",
      MAX_GROUPS_PER_USER: "50",
      MAX_BOARDS_PER_GROUP: "200",
      PRESIGN_TTL_SECONDS: "600",
      MAX_ROOM_PEERS: "2",
      MAX_ACTIVE_ROOMS_PER_USER: "3",
      ROOM_IDLE_TTL_MS: "86400000",
      ROOM_EMPTY_IDLE_TTL_MS: "21600000",
      ROOM_ASSET_GRACE_MS: "600000",
      MAX_WS_MSG_BYTES: "524288",
      LIVE_ROOMS: liveRoomsNs as unknown as DurableObjectNamespace,
      USER_ROOMS: userRoomsNs as unknown as DurableObjectNamespace,
      MONGODB_URI: "mongodb://unused",
      S3_ACCESS_KEY_ID: "test-key",
      S3_SECRET_ACCESS_KEY: "test-secret",
    };

    const verifier: TokenVerifier = {
      async verify(token: string): Promise<AuthClaims> {
        const u = USERS[token];
        if (u) return u;
        const { HttpError } = await import("../src/env");
        throw new HttpError(401, "unauthorized", "Invalid token");
      },
    };

    app = createApp({
      verifier,
      getRepo: async () => {
        mongoCalled = true;
        return new InMemoryRepo();
      },
      getStore: () => store,
      rateLimiter,
    });
  });

  async function req(
    method: string,
    path: string,
    token: string,
    body?: unknown,
    extraHeaders?: Record<string, string>,
  ): Promise<Response> {
    const headers: Record<string, string> = {
      Authorization: `Bearer ${token}`,
      ...extraHeaders,
    };
    let rawBody: string | undefined;
    if (body !== undefined) {
      headers["Content-Type"] = "application/json";
      rawBody = JSON.stringify(body);
    }
    return app.fetch(
      new Request(`https://api.example.test${path}`, {
        method,
        headers,
        body: rawBody,
      }),
      env,
    );
  }

  async function connectWs(
    code: string,
    token: string,
    sinceSeq?: number,
  ): Promise<MockPeerSocket> {
    const qs = sinceSeq !== undefined ? `?sinceSeq=${sinceSeq}` : "";
    const res = await req("GET", `/v1/live/rooms/${code}/ws${qs}`, token, undefined, {
      Upgrade: "websocket",
    });
    expect(res.status).toBe(101);
    return (res as unknown as { webSocket: MockPeerSocket }).webSocket;
  }

  it("validates CBOR client protocol frames and rejects malformed/oversized input", () => {
    const encoded = encodeClientMessage({
      t: "op",
      clientOpId: "op-1",
      changes: [{ id: "obj-1", cbor: new Uint8Array([1, 2, 3]) }],
      title: "Team Brainstorm",
    });
    const decoded = decodeClientMessage(encoded, 512 * 1024);
    expect(decoded.t).toBe("op");
    if (decoded.t === "op") {
      expect(decoded.clientOpId).toBe("op-1");
      expect(decoded.title).toBe("Team Brainstorm");
      expect(decoded.changes[0]?.cbor).toEqual(new Uint8Array([1, 2, 3]));
    }

    expect(() => decodeClientMessage(new Uint8Array([]), 1024)).toThrow(ProtocolError);
    expect(() => decodeClientMessage(new Uint8Array([0xff, 0xff]), 1024)).toThrow(ProtocolError);
    expect(() => decodeClientMessage(encoded, 8)).toThrow(ProtocolError);
    expect(() =>
      decodeClientMessage(
        encodeClientMessage({ t: "cursor", x: Number.NaN, y: 0, tool: 0 }),
        1024,
      ),
    ).toThrow(ProtocolError);
  });

  it("creates rooms (read-only by default), lists in UserRooms, enforces max-3 cap, and never touches MongoDB", async () => {
    const r1 = await req("POST", "/v1/live/rooms", "alice", { title: "Math Lecture" });
    expect(r1.status).toBe(201);
    const d1 = (await r1.json()) as { code: string; readOnly: boolean; hostUserId: string };
    expect(d1.readOnly).toBe(true);
    expect(d1.hostUserId).toBe("user_alice");
    expect(d1.code).toMatch(/^[A-Z2-9]{4}-[A-Z2-9]{4}$/);

    const r2 = await req("POST", "/v1/live/rooms", "alice", { title: "Room 2", readOnly: false });
    expect(r2.status).toBe(201);
    const d2 = (await r2.json()) as { code: string; readOnly: boolean };
    expect(d2.readOnly).toBe(false);

    const r3 = await req("POST", "/v1/live/rooms", "alice", { title: "Room 3" });
    expect(r3.status).toBe(201);

    // 4th room hits maxActiveRoomsPerUser = 3
    const r4 = await req("POST", "/v1/live/rooms", "alice", { title: "Room 4" });
    expect(r4.status).toBe(409);

    // GET /v1/live/rooms lists the 3 active rooms
    const listRes = await req("GET", "/v1/live/rooms", "alice");
    expect(listRes.status).toBe(200);
    const listData = (await listRes.json()) as { rooms: Array<{ code: string; title: string }> };
    expect(listData.rooms).toHaveLength(3);

    // Deleting one via DELETE /v1/live/rooms/:code frees a slot
    const delRes = await req("DELETE", `/v1/live/rooms/${d1.code}`, "alice");
    expect(delRes.status).toBe(200);

    const listAfter = (await (await req("GET", "/v1/live/rooms", "alice")).json()) as {
      rooms: Array<{ code: string }>;
    };
    expect(listAfter.rooms).toHaveLength(2);
    expect(mongoCalled).toBe(false);
  });

  it("supports seeding once, read-only enforcement, collaborative ops, title/style edits by anyone, and late-join catch-up", async () => {
    const createRes = await req("POST", "/v1/live/rooms", "alice", {
      title: "Seeded Board",
      seeded: true,
    });
    const { code } = (await createRes.json()) as { code: string };

    // Host seeds initial objects once
    const seedRes = await req("POST", `/v1/live/rooms/${code}/seed`, "alice", {
      title: "Architecture",
      objects: [{ id: "obj-seed-1", cborB64: Buffer.from([10, 20, 30]).toString("base64") }],
    });
    expect(seedRes.status).toBe(200);

    // Second seed attempt is rejected
    const seedAgain = await req("POST", `/v1/live/rooms/${code}/seed`, "alice", {
      objects: [],
    });
    expect(seedAgain.status).toBe(409);

    // Alice (host) & Bob join
    const aliceWs = await connectWs(code, "alice");
    const aliceMsgs = aliceWs.drainMessages();
    expect(aliceMsgs[0]?.t).toBe("welcome");
    if (aliceMsgs[0]?.t === "welcome") {
      expect(aliceMsgs[0].readOnly).toBe(true);
      expect(aliceMsgs[0].objects).toHaveLength(1);
      expect(aliceMsgs[0].objects?.[0]?.id).toBe("obj-seed-1");
    }

    const bobWs = await connectWs(code, "bob");
    const bobWelcome = bobWs.drainMessages()[0];
    expect(bobWelcome?.t).toBe("welcome");
    // Alice receives presence joined for Bob
    const alicePres = aliceWs.drainMessages();
    expect(alicePres.some((m) => m.t === "presence" && m.event === "joined" && m.peer.userId === "user_bob")).toBe(true);

    // Room is read-only by default -> Bob's op is forbidden
    await liveRoomsNs.sendFromClient(code, bobWs, {
      t: "op",
      clientOpId: "bob-op-1",
      changes: [{ id: "obj-bob-1", cbor: new Uint8Array([1, 2]) }],
    });
    const bobErr = bobWs.drainMessages()[0];
    expect(bobErr?.t).toBe("error");
    if (bobErr?.t === "error") {
      expect(bobErr.code).toBe("forbidden");
      expect(bobErr.clientOpId).toBe("bob-op-1");
    }

    // Host disables read-only -> both get room_settings
    await liveRoomsNs.sendFromClient(code, aliceWs, {
      t: "host_control",
      action: "set_read_only",
      value: false,
    });
    const bobSettings = bobWs.drainMessages().find((m) => m.t === "room_settings");
    expect(bobSettings).toMatchObject({ t: "room_settings", readOnly: false });
    aliceWs.drainMessages();

    // Now Bob can add an object AND update title + style (title change flushes immediately)
    await liveRoomsNs.sendFromClient(code, bobWs, {
      t: "op",
      clientOpId: "bob-op-2",
      changes: [{ id: "obj-bob-1", cbor: new Uint8Array([4, 5, 6]) }],
      title: "Updated By Bob",
      style: new Uint8Array([9, 8, 7]),
    });
    const bobAck = bobWs.drainMessages()[0];
    expect(bobAck).toEqual({ t: "ack", clientOpId: "bob-op-2", seq: 1 });
    const aliceBroadcast = aliceWs.drainMessages()[0];
    expect(aliceBroadcast?.t).toBe("op");
    if (aliceBroadcast?.t === "op") {
      expect(aliceBroadcast.seq).toBe(1);
      expect(aliceBroadcast.title).toBe("Updated By Bob");
      expect(aliceBroadcast.style).toEqual(new Uint8Array([9, 8, 7]));
    }

    // Idempotent duplicate clientOpId returns same seq without rebroadcast
    await liveRoomsNs.sendFromClient(code, bobWs, {
      t: "op",
      clientOpId: "bob-op-2",
      changes: [{ id: "obj-bob-1", cbor: new Uint8Array([4, 5, 6]) }],
    });
    expect(bobWs.drainMessages()[0]).toEqual({ t: "ack", clientOpId: "bob-op-2", seq: 1 });
    expect(aliceWs.drainMessages()).toHaveLength(0);

    // Bob disconnects and reconnects with sinceSeq=0 -> incremental catch-up via ops[]
    await liveRoomsNs.closeFromClient(code, bobWs);
    aliceWs.drainMessages();
    const bobWs2 = await connectWs(code, "bob", 0);
    const welcome2 = bobWs2.drainMessages()[0];
    expect(welcome2?.t).toBe("welcome");
    if (welcome2?.t === "welcome") {
      expect(welcome2.catchUp).toBe(true);
      expect(welcome2.ops).toHaveLength(1);
      expect(welcome2.ops?.[0]?.seq).toBe(1);
      expect(welcome2.title).toBe("Updated By Bob");
    }
  });

  it("enforces single-device replacement (4009), soft locks, room cap (4008), lock room, and kick & ban (4003)", async () => {
    const createRes = await req("POST", "/v1/live/rooms", "alice", {
      title: "Collab",
      readOnly: false,
    });
    const { code } = (await createRes.json()) as { code: string };

    const aliceWs = await connectWs(code, "alice");
    const bobWs1 = await connectWs(code, "bob");
    aliceWs.drainMessages();
    bobWs1.drainMessages();

    // Room peer cap is 2 -> Carol gets 4008
    const carolWs = await connectWs(code, "carol");
    expect(carolWs.closed).toBe(true);
    expect(carolWs.closeCode).toBe(LIVE_CLOSE_CODES.ROOM_FULL);

    // Bob connects from second device -> first socket replaced with 4009
    const bobWs2 = await connectWs(code, "bob");
    expect(bobWs1.closed).toBe(true);
    expect(bobWs1.closeCode).toBe(LIVE_CLOSE_CODES.REPLACED);
    expect(bobWs2.closed).toBe(false);
    bobWs2.drainMessages();

    // Alice acquires soft lock on text-1
    await liveRoomsNs.sendFromClient(code, aliceWs, { t: "lock_acquire", objectId: "text-1" });
    const lockMsg = bobWs2.drainMessages().find((m) => m.t === "lock_state");
    expect(lockMsg).toMatchObject({ t: "lock_state", objectId: "text-1", ownerUserId: "user_alice", granted: true });
    aliceWs.drainMessages();

    // Bob tries to acquire same lock -> denied
    await liveRoomsNs.sendFromClient(code, bobWs2, { t: "lock_acquire", objectId: "text-1" });
    const denied = bobWs2.drainMessages()[0];
    expect(denied).toMatchObject({ t: "lock_state", objectId: "text-1", ownerUserId: "user_alice", granted: false });

    // Bob tries to mutate locked object -> conflict error
    await liveRoomsNs.sendFromClient(code, bobWs2, {
      t: "op",
      clientOpId: "bob-conflict",
      changes: [{ id: "text-1", cbor: new Uint8Array([1]) }],
    });
    const conflict = bobWs2.drainMessages()[0];
    expect(conflict).toMatchObject({ t: "error", code: "conflict", clientOpId: "bob-conflict" });

    // Host only kicks Bob -> Bob closed with 4003, no ban list, and he can join again
    aliceWs.drainMessages();
    await liveRoomsNs.sendFromClient(code, aliceWs, {
      t: "host_control",
      action: "kick_user",
      userId: "user_bob",
    });
    expect(bobWs2.closed).toBe(true);
    expect(bobWs2.closeCode).toBe(LIVE_CLOSE_CODES.FORBIDDEN);
    expect(new TextEncoder().encode(bobWs2.closeReason ?? "").length).toBeLessThanOrEqual(123);
    const afterKick = aliceWs.drainMessages();
    expect(afterKick.some((m) => m.t === "presence" && m.event === "left")).toBe(true);
    expect(afterKick.some((m) => m.t === "ban_list")).toBe(false);
    const bobWs3 = await connectWs(code, "bob");
    expect(bobWs3.closed).toBe(false);

    // Only the host can kick, ban or unban
    bobWs3.drainMessages();
    for (const action of ["kick_user", "ban_user", "unban_user"] as const) {
      await liveRoomsNs.sendFromClient(code, bobWs3, { t: "host_control", action, userId: "user_alice" });
      expect(bobWs3.drainMessages()[0]).toMatchObject({ t: "error", code: "forbidden" });
    }
    // ... and never themselves
    aliceWs.drainMessages();
    await liveRoomsNs.sendFromClient(code, aliceWs, { t: "host_control", action: "ban_user", userId: "user_alice" });
    expect(aliceWs.drainMessages()[0]).toMatchObject({ t: "error", code: "invalid_data" });

    // Host bans Bob -> Bob closed with 4003 and cannot rejoin
    await liveRoomsNs.sendFromClient(code, aliceWs, {
      t: "host_control",
      action: "ban_user",
      userId: "user_bob",
    });
    expect(bobWs3.closed).toBe(true);
    expect(bobWs3.closeCode).toBe(LIVE_CLOSE_CODES.FORBIDDEN);
    const banList = aliceWs.drainMessages().find((m) => m.t === "ban_list");
    expect(banList).toMatchObject({ t: "ban_list", users: [{ userId: "user_bob" }] });
    if (banList?.t === "ban_list") expect(banList.users[0]?.displayName).toBeTruthy();

    const bobRetry = await connectWs(code, "bob");
    expect(bobRetry.closed).toBe(true);
    expect(bobRetry.closeCode).toBe(LIVE_CLOSE_CODES.FORBIDDEN);

    // Host locks room -> Carol cannot join (4003), but host can rejoin and keeps host controls
    await liveRoomsNs.sendFromClient(code, aliceWs, {
      t: "host_control",
      action: "set_locked",
      value: true,
    });
    const carolLocked = await connectWs(code, "carol");
    expect(carolLocked.closed).toBe(true);
    expect(carolLocked.closeCode).toBe(LIVE_CLOSE_CODES.FORBIDDEN);

    await liveRoomsNs.closeFromClient(code, aliceWs);
    const aliceRejoin = await connectWs(code, "alice");
    expect(aliceRejoin.closed).toBe(false);
    const rejoinWelcome = aliceRejoin.drainMessages()[0] as Extract<ServerMessage, { t: "welcome" }>;
    expect(rejoinWelcome.t).toBe("welcome");
    expect(rejoinWelcome.hostUserId).toBe("user_alice");
    expect(rejoinWelcome.locked).toBe(true);

    // The ban list comes again after a reconnect, and unbanning lets Bob back in
    await liveRoomsNs.closeFromClient(code, aliceRejoin);
    const aliceAgain = await connectWs(code, "alice");
    expect(aliceAgain.drainMessages().map((m) => m.t)).toEqual(["welcome", "ban_list"]);
    await liveRoomsNs.sendFromClient(code, aliceAgain, { t: "host_control", action: "set_locked", value: false });
    aliceAgain.drainMessages();
    await liveRoomsNs.sendFromClient(code, aliceAgain, {
      t: "host_control",
      action: "unban_user",
      userId: "user_bob",
    });
    expect(aliceAgain.drainMessages()).toEqual([{ t: "ban_list", users: [] }]);
    const bobBack = await connectWs(code, "bob");
    expect(bobBack.closed).toBe(false);
  });

  it("lets the host set one person to edit or view only, apart from the room setting", async () => {
    env.MAX_ROOM_PEERS = "3";
    const createRes = await req("POST", "/v1/live/rooms", "alice", { title: "Access", readOnly: false });
    const { code } = (await createRes.json()) as { code: string };
    const aliceWs = await connectWs(code, "alice");
    let bobWs = await connectWs(code, "bob");
    const carolWs = await connectWs(code, "carol");
    const drainAll = () => [aliceWs, bobWs, carolWs].forEach((w) => w.drainMessages());
    const setBob = (value: boolean) =>
      liveRoomsNs.sendFromClient(code, aliceWs, {
        t: "host_control",
        action: "set_user_read_only",
        userId: "user_bob",
        value,
      });
    const setRoom = (value: boolean) =>
      liveRoomsNs.sendFromClient(code, aliceWs, { t: "host_control", action: "set_read_only", value });
    let n = 0;
    const mayEdit = async (ws: MockPeerSocket): Promise<boolean> => {
      ws.drainMessages();
      n += 1;
      await liveRoomsNs.sendFromClient(code, ws, {
        t: "op",
        clientOpId: `access-${n}`,
        changes: [{ id: `o-${n}`, cbor: new Uint8Array([1]) }],
      });
      await liveRoomsNs.flush(code);
      const answer = ws.drainMessages()[0];
      if (answer?.t === "error") expect(answer.code).toBe("forbidden");
      return answer?.t === "ack";
    };
    const mayUpload = async (user: string): Promise<boolean> => {
      const res = await req("POST", `/v1/live/rooms/${code}/assets/prepare`, user, {
        hash: makeHash("b"),
        mime: "image/png",
        size: 10,
      });
      return res.status === 200;
    };

    // Editable room, Bob to view only: his lock goes, and he can neither edit, draw, lock nor upload
    await liveRoomsNs.sendFromClient(code, bobWs, { t: "lock_acquire", objectId: "bobs-text" });
    drainAll();
    await setBob(true);
    const seen = carolWs.drainMessages();
    expect(seen).toContainEqual({ t: "user_access", userId: "user_bob", access: "view" });
    expect(seen.find((m) => m.t === "lock_state")).toMatchObject({ objectId: "bobs-text", ownerUserId: "" });
    expect(await mayEdit(bobWs)).toBe(false);
    expect(await mayEdit(carolWs)).toBe(true);
    expect(await mayUpload("bob")).toBe(false);
    expect(await mayUpload("carol")).toBe(true);
    drainAll();
    await liveRoomsNs.sendFromClient(code, bobWs, { t: "live_ink", done: true });
    expect(carolWs.drainMessages()).toHaveLength(0);
    await liveRoomsNs.sendFromClient(code, bobWs, { t: "lock_acquire", objectId: "x" });
    expect(bobWs.drainMessages()[0]).toMatchObject({ t: "lock_state", granted: false });

    // The room setting does not change it, nor does leaving and coming back
    await setRoom(true);
    await setRoom(false);
    expect(await mayEdit(bobWs)).toBe(false);
    await liveRoomsNs.closeFromClient(code, bobWs);
    carolWs.drainMessages();
    bobWs = await connectWs(code, "bob");
    const welcome = bobWs.drainMessages()[0];
    if (welcome?.t !== "welcome") throw new Error("no welcome");
    expect(welcome.peers.find((p) => p.userId === "user_bob")?.access).toBe("view");
    expect(welcome.peers.find((p) => p.userId === "user_carol")).not.toHaveProperty("access");
    expect(carolWs.drainMessages()).toContainEqual(
      expect.objectContaining({ t: "presence", peer: expect.objectContaining({ access: "view" }) }),
    );
    expect(await mayEdit(bobWs)).toBe(false);

    // Back to the same as the room: follows the room again
    drainAll();
    await setBob(false);
    expect(bobWs.drainMessages()).toContainEqual({ t: "user_access", userId: "user_bob", access: "room" });
    expect(await mayEdit(bobWs)).toBe(true);
    await setRoom(true);
    expect(await mayEdit(bobWs)).toBe(false);

    // View-only room, only Bob may edit. Turning the room setting on again leaves his lock alone.
    await setBob(false);
    expect(await mayEdit(bobWs)).toBe(true);
    expect(await mayEdit(carolWs)).toBe(false);
    await liveRoomsNs.sendFromClient(code, bobWs, { t: "lock_acquire", objectId: "bobs-text" });
    drainAll();
    await setRoom(true);
    expect(carolWs.drainMessages().some((m) => m.t === "lock_state")).toBe(false);

    // Only the host can, never for themselves, and only for people of this room
    await liveRoomsNs.sendFromClient(code, bobWs, {
      t: "host_control",
      action: "set_user_read_only",
      userId: "user_carol",
      value: false,
    });
    expect(bobWs.drainMessages().at(-1)).toMatchObject({ t: "error", code: "forbidden" });
    for (const userId of ["user_alice", "user_nobody"]) {
      aliceWs.drainMessages();
      await liveRoomsNs.sendFromClient(code, aliceWs, {
        t: "host_control",
        action: "set_user_read_only",
        userId,
        value: true,
      });
      expect(aliceWs.drainMessages()).toMatchObject([{ t: "error", code: "invalid_data" }]);
    }
    expect(await mayEdit(aliceWs)).toBe(true);
    expect(() =>
      decodeClientMessage(
        encodeClientMessage({ t: "host_control", action: "set_user_read_only", userId: "user_bob" }),
        524288,
      ),
    ).toThrow(ProtocolError);
  });

  it("handles asset upload, post-end 10-minute grace window, and B2 purge on cleanup alarm", async () => {
    const createRes = await req("POST", "/v1/live/rooms", "alice", {
      title: "Assets Room",
      readOnly: false,
    });
    const { code } = (await createRes.json()) as { code: string };

    const aliceWs = await connectWs(code, "alice");
    const bobWs = await connectWs(code, "bob");
    aliceWs.drainMessages();
    bobWs.drainMessages();

    const hash = makeHash("a");
    const prepRes = await req("POST", `/v1/live/rooms/${code}/assets/prepare`, "bob", {
      hash,
      mime: "image/png",
      size: 1234,
    });
    expect(prepRes.status).toBe(200);
    const prepData = (await prepRes.json()) as { alreadyUploaded: boolean; uploadUrl: string; s3Key: string };
    expect(prepData.alreadyUploaded).toBe(false);
    expect(prepData.s3Key).toBe(`live/${code}/assets/${hash}`);

    // Simulate B2 PUT upload
    store.putSimulated(prepData.s3Key, 1234, "image/png");

    const commitRes = await req("POST", `/v1/live/rooms/${code}/assets/commit`, "bob", {
      hash,
      mime: "image/png",
      size: 1234,
    });
    expect(commitRes.status).toBe(200);

    // Host ends room -> peers get room_ended with 10-min grace window
    await liveRoomsNs.sendFromClient(code, aliceWs, {
      t: "host_control",
      action: "end_room",
    });
    const endedMsg = bobWs.drainMessages().find((m) => m.t === "room_ended");
    expect(endedMsg?.t).toBe("room_ended");
    if (endedMsg?.t === "room_ended") {
      expect(endedMsg.reason).toBe("host_ended");
      expect(endedMsg.assetGraceUntil).toBe(now + 600_000);
    }

    // During 10-min grace window, Bob can still download asset for Copy to My Boards / Export
    now += 300_000;
    const dlDuringGrace = await req("GET", `/v1/live/rooms/${code}/assets/${hash}`, "bob");
    expect(dlDuringGrace.status).toBe(200);
    const dlJson = (await dlDuringGrace.json()) as { downloadUrl: string };
    expect(dlJson.downloadUrl).toContain(hash);

    // Non-member Carol is forbidden even during grace
    const carolDl = await req("GET", `/v1/live/rooms/${code}/assets/${hash}`, "carol");
    expect(carolDl.status).toBe(403);

    // After 10-min grace alarm fires -> B2 asset is deleted and DO storage wiped
    now += 301_000;
    await liveRoomsNs.triggerAlarm(code);
    expect(store.objects.has(prepData.s3Key)).toBe(false);

    const dlAfterPurge = await req("GET", `/v1/live/rooms/${code}/assets/${hash}`, "bob");
    expect(dlAfterPurge.status).toBe(404);
  });

  it("relays live_ink and live_preview ephemerally, validates payloads, and debounces idle alarms", async () => {
    const createRes = await req("POST", "/v1/live/rooms", "alice", {
      title: "Streaming Room",
      readOnly: true,
    });
    const { code } = (await createRes.json()) as { code: string };

    const aliceWs = await connectWs(code, "alice");
    const bobWs = await connectWs(code, "bob");
    aliceWs.drainMessages();
    bobWs.drainMessages();

    // Host streams live_ink delta -> relayed to Bob with userId, no seq increment
    const points = new Uint8Array(24); // 2 points * 12 bytes
    new DataView(points.buffer).setFloat32(0, 10, true);
    new DataView(points.buffer).setFloat32(4, 20, true);
    new DataView(points.buffer).setFloat32(8, 0.5, true);
    await liveRoomsNs.sendFromClient(code, aliceWs, {
      t: "live_ink",
      reset: true,
      from: 0,
      origin: [1, 2],
      texture: 1,
      color: 0xff112233,
      thickness: 4,
      points,
      stablePoints: 1,
    });
    const bobInk = bobWs.drainMessages()[0];
    expect(bobInk?.t).toBe("live_ink");
    if (bobInk?.t === "live_ink") {
      expect(bobInk.userId).toBe("user_alice");
      expect(bobInk.reset).toBe(true);
      expect(bobInk.from).toBe(0);
      expect(bobInk.points).toEqual(points);
    }

    // Host streams live_preview lift, objects, and clear
    await liveRoomsNs.sendFromClient(code, aliceWs, {
      t: "live_preview",
      kind: "lift",
      ids: ["obj-1"],
      matrix: [1, 0, 0, 1, 50, -25],
    });
    const bobLift = bobWs.drainMessages()[0];
    expect(bobLift).toEqual({
      t: "live_preview",
      userId: "user_alice",
      kind: "lift",
      ids: ["obj-1"],
      matrix: [1, 0, 0, 1, 50, -25],
    });

    await liveRoomsNs.sendFromClient(code, aliceWs, {
      t: "live_preview",
      kind: "objects",
      objects: [new Uint8Array([1, 2, 3])],
    });
    const bobObjPrev = bobWs.drainMessages()[0];
    expect(bobObjPrev).toEqual({
      t: "live_preview",
      userId: "user_alice",
      kind: "objects",
      objects: [new Uint8Array([1, 2, 3])],
    });

    await liveRoomsNs.sendFromClient(code, aliceWs, {
      t: "live_preview",
      kind: "clear",
    });
    expect(bobWs.drainMessages()[0]).toEqual({
      t: "live_preview",
      userId: "user_alice",
      kind: "clear",
    });

    // Read-only non-host peer's live_ink & live_preview are silently ignored
    await liveRoomsNs.sendFromClient(code, bobWs, { t: "live_ink", points });
    await liveRoomsNs.sendFromClient(code, bobWs, { t: "live_preview", kind: "clear" });
    expect(aliceWs.drainMessages()).toHaveLength(0);

    // Malformed live_ink (not multiple of 12 bytes) & oversized live_preview return error
    expect(() =>
      decodeClientMessage(encodeClientMessage({ t: "live_ink", points: new Uint8Array(7) }), 512 * 1024),
    ).toThrow(ProtocolError);
    expect(() =>
      decodeClientMessage(
        encodeClientMessage({
          t: "live_preview",
          kind: "objects",
          objects: Array.from({ length: 51 }, () => new Uint8Array([1])),
        }),
        512 * 1024,
      ),
    ).toThrow(ProtocolError);

    // Confirm ephemeral relay did NOT create ops rows or advance last_seq
    const handle = liveRoomsNs.rooms.get(code)!;
    const opCountRow = handle.state.sqlAdapter.exec("SELECT COUNT(*) AS n FROM ops").toArray()[0];
    expect(Number(opCountRow?.n ?? 0)).toBe(0);

    // Debounced touchIdleAlarm: rapid ops within 15 min do NOT call setAlarm again
    const callsBeforeOps = handle.state.setAlarmCalls;
    now += 10_000;
    await liveRoomsNs.sendFromClient(code, aliceWs, {
      t: "op",
      clientOpId: "op-a",
      changes: [{ id: "obj-a", cbor: new Uint8Array([1]) }],
    });
    now += 20_000;
    await liveRoomsNs.sendFromClient(code, aliceWs, {
      t: "op",
      clientOpId: "op-b",
      changes: [{ id: "obj-b", cbor: new Uint8Array([2]) }],
    });
    expect(handle.state.setAlarmCalls).toBe(callsBeforeOps);

    // After > 15 min, next op refreshes alarm once committed
    now += 16 * 60 * 1000;
    await liveRoomsNs.sendFromClient(code, aliceWs, {
      t: "op",
      clientOpId: "op-c",
      changes: [{ id: "obj-c", cbor: new Uint8Array([3]) }],
    });
    await liveRoomsNs.flush(code);
    expect(handle.state.setAlarmCalls).toBe(callsBeforeOps + 1);
  });

  it("resolves real display names via UserRooms cache, MongoDB fallback, and Clerk userinfo", async () => {
    const sharedRepo = new InMemoryRepo();
    let repoCalls = 0;
    let userInfoCalls = 0;
    const localUsers: Record<string, AuthClaims> = {
      minimal_a: { userId: "u_min_a", displayName: "Whiteboard User", email: "", avatarUrl: "" },
      minimal_b: { userId: "u_min_b", displayName: "Whiteboard User", email: "", avatarUrl: "" },
      minimal_c: { userId: "u_min_c", displayName: "Whiteboard User", email: "", avatarUrl: "" },
    };

    const customApp = createApp({
      verifier: {
        async verify(token: string) {
          const u = localUsers[token];
          if (u) return u;
          const { HttpError } = await import("../src/env");
          throw new HttpError(401, "unauthorized", "Invalid token");
        },
      },
      getRepo: async () => {
        repoCalls += 1;
        return sharedRepo;
      },
      getStore: () => store,
      rateLimiter,
      fetchUserInfo: async (token: string) => {
        userInfoCalls += 1;
        if (token === "minimal_c") {
          return {
            displayName: "Carol From Clerk",
            email: "carol@clerk.test",
            avatarUrl: "https://cdn.example.com/carol-real.png",
          };
        }
        return null;
      },
    });

    const customReq = (method: string, path: string, token: string, body?: unknown, extra?: Record<string, string>) => {
      const headers: Record<string, string> = { Authorization: `Bearer ${token}`, ...extra };
      if (body !== undefined) headers["Content-Type"] = "application/json";
      return customApp.request(
        path,
        { method, headers, body: body !== undefined ? JSON.stringify(body) : undefined },
        env,
      );
    };

    const joinWs = async (code: string, token: string) => {
      const res = await customReq("GET", `/v1/live/rooms/${code}/ws`, token, undefined, {
        Upgrade: "websocket",
      });
      expect(res.status).toBe(101);
      return (res as unknown as { webSocket: MockPeerSocket }).webSocket;
    };

    // Create a room hosted by minimal_a
    const createRes = await customReq("POST", "/v1/live/rooms", "minimal_a", { title: "Names Test" });
    expect(createRes.status).toBe(201);
    const { code } = (await createRes.json()) as { code: string };

    // 1. User A updates display name via PATCH /v1/me -> cached in UserRooms -> WS join hits 0 MongoDB calls
    const patchRes = await customReq("PATCH", "/v1/me", "minimal_a", { displayName: "Alice Real" });
    expect(patchRes.status).toBe(200);
    const callsAfterPatch = repoCalls;
    const wsA = await joinWs(code, "minimal_a");
    expect(repoCalls).toBe(callsAfterPatch);
    const welcomeA = wsA.drainMessages()[0] as Extract<ServerMessage, { t: "welcome" }>;
    expect(welcomeA.peers.find((p) => p.userId === "u_min_a")?.displayName).toBe("Alice Real");

    // 2. Existing User B has name only in MongoDB (no UserRooms cache yet) -> falls back once & caches
    await sharedRepo.upsertUserFromClaims(
      { userId: "u_min_b", displayName: "Bob Mongo", email: "bob@test.com", avatarUrl: "https://cdn.example.com/bob.png" },
      now,
    );
    const callsBeforeB1 = repoCalls;
    const wsB1 = await joinWs(code, "minimal_b");
    expect(repoCalls).toBe(callsBeforeB1 + 1);
    const welcomeB1 = wsB1.drainMessages()[0] as Extract<ServerMessage, { t: "welcome" }>;
    expect(welcomeB1.peers.find((p) => p.userId === "u_min_b")?.displayName).toBe("Bob Mongo");
    expect(welcomeB1.peers.find((p) => p.userId === "u_min_b")?.avatarUrl).toBe("https://cdn.example.com/bob.png");

    // Second join for B hits UserRooms cache -> 0 MongoDB calls
    await liveRoomsNs.closeFromClient(code, wsB1);
    const callsBeforeB2 = repoCalls;
    const wsB2 = await joinWs(code, "minimal_b");
    expect(repoCalls).toBe(callsBeforeB2);
    const welcomeB2 = wsB2.drainMessages()[0] as Extract<ServerMessage, { t: "welcome" }>;
    expect(welcomeB2.peers.find((p) => p.userId === "u_min_b")?.displayName).toBe("Bob Mongo");

    // 3. Brand-new User C calls GET /v1/me -> hydrates from Clerk userinfo into MongoDB & UserRooms
    const meC1 = await customReq("GET", "/v1/me", "minimal_c");
    expect(meC1.status).toBe(200);
    const meC1Json = (await meC1.json()) as { user: { displayName: string; email: string; avatarUrl: string } };
    expect(meC1Json.user.displayName).toBe("Carol From Clerk");
    expect(meC1Json.user.email).toBe("carol@clerk.test");
    expect(meC1Json.user.avatarUrl).toBe("https://cdn.example.com/carol-real.png");
    expect(userInfoCalls).toBe(1);

    // Repeating GET /v1/me for hydrated user does NOT call Clerk userinfo again or overwrite email/avatar
    const meC2 = await customReq("GET", "/v1/me", "minimal_c");
    const meC2Json = (await meC2.json()) as { user: { displayName: string; email: string; avatarUrl: string } };
    expect(meC2Json.user.displayName).toBe("Carol From Clerk");
    expect(meC2Json.user.email).toBe("carol@clerk.test");
    expect(meC2Json.user.avatarUrl).toBe("https://cdn.example.com/carol-real.png");
    expect(userInfoCalls).toBe(1);

    // Custom display name set via PATCH /v1/me is never overwritten by subsequent GET /v1/me
    await customReq("PATCH", "/v1/me", "minimal_c", { displayName: "Carol Custom" });
    const meC3 = await customReq("GET", "/v1/me", "minimal_c");
    const meC3Json = (await meC3.json()) as { user: { displayName: string } };
    expect(meC3Json.user.displayName).toBe("Carol Custom");
  });

  it("batches op writes with held acks, stores locks on attachments, and keeps hot paths SQL-free", async () => {
    const createRes = await req("POST", "/v1/live/rooms", "alice", {
      title: "Budget Room",
      readOnly: false,
    });
    const { code } = (await createRes.json()) as { code: string };
    const aliceWs = await connectWs(code, "alice");
    const bobWs = await connectWs(code, "bob");
    aliceWs.drainMessages();
    bobWs.drainMessages();

    const handle = liveRoomsNs.rooms.get(code)!;

    // 1. 50 ephemeral cursor + live_ink + live_preview frames -> 0 SQL reads, 0 SQL writes
    handle.state.sqlAdapter.resetCounters();
    for (let i = 0; i < 20; i++) {
      await liveRoomsNs.sendFromClient(code, aliceWs, { t: "cursor", x: i, y: i, tool: 0 });
    }
    const pts = new Uint8Array(12);
    for (let i = 0; i < 15; i++) {
      await liveRoomsNs.sendFromClient(code, aliceWs, { t: "live_ink", points: pts });
      await liveRoomsNs.sendFromClient(code, aliceWs, { t: "live_preview", kind: "clear" });
    }
    expect(handle.state.sqlAdapter.rowsRead).toBe(0);
    expect(handle.state.sqlAdapter.rowsWritten).toBe(0);
    bobWs.drainMessages();

    // 2. Attachment-based soft locks -> 0 SQL reads/writes, survive hibernation, cap safely > 24
    handle.state.sqlAdapter.resetCounters();
    await liveRoomsNs.sendFromClient(code, aliceWs, { t: "lock_acquire", objectId: "lk-keep" });
    await liveRoomsNs.sendFromClient(code, aliceWs, { t: "lock_acquire", objectId: "lk-keep" });
    await liveRoomsNs.sendFromClient(code, aliceWs, { t: "lock_release", objectId: "lk-keep" });
    expect(handle.state.sqlAdapter.rowsRead).toBe(0);
    expect(handle.state.sqlAdapter.rowsWritten).toBe(0);

    // Acquire 30 locks (> MAX_LOCKS_PER_PEER = 24) -> never throws attachment size limit
    for (let i = 0; i < 30; i++) {
      now += 1;
      await liveRoomsNs.sendFromClient(code, aliceWs, { t: "lock_acquire", objectId: `lock-obj-${i}` });
    }
    // Simulate hibernation restart: lock-obj-29 is still enforced from attachment!
    liveRoomsNs.simulateRestart(code);
    bobWs.drainMessages();
    await liveRoomsNs.sendFromClient(code, bobWs, { t: "lock_acquire", objectId: "lock-obj-29" });
    expect(bobWs.drainMessages()[0]).toMatchObject({
      t: "lock_state",
      objectId: "lock-obj-29",
      ownerUserId: "user_alice",
      granted: false,
    });
    // Clean up Alice's locks
    for (let i = 0; i < 30; i++) {
      await liveRoomsNs.sendFromClient(code, aliceWs, { t: "lock_release", objectId: `lock-obj-${i}` });
    }
    aliceWs.drainMessages();
    bobWs.drainMessages();

    // 3. 10 new strokes broadcast immediately, hold acks until flush, and write <= 2 SQL rows total
    handle.state.sqlAdapter.resetCounters();
    for (let i = 0; i < 10; i++) {
      await liveRoomsNs.sendFromClient(code, aliceWs, {
        t: "op",
        clientOpId: `stroke-${i}`,
        changes: [{ id: `s-${i}`, cbor: new Uint8Array([i + 1, 2, 3]) }],
      });
    }
    // Bob sees all 10 strokes immediately
    expect(bobWs.drainMessages().filter((m) => m.t === "op")).toHaveLength(10);
    // Alice has 0 acks before commit
    expect(aliceWs.drainMessages()).toHaveLength(0);
    expect(handle.state.sqlAdapter.rowsWritten).toBe(0);

    // Flush commits in 1 object_chunks row + 1 ops row = 2 rows written
    await liveRoomsNs.flush(code);
    expect(handle.state.sqlAdapter.rowsWritten).toBe(2);
    const aliceAcks = aliceWs.drainMessages();
    expect(aliceAcks.filter((m) => m.t === "ack")).toHaveLength(10);

    // 4. Moving 20 objects in one op writes <= 2 SQL rows
    handle.state.sqlAdapter.resetCounters();
    const moveChanges = Array.from({ length: 20 }, (_, i) => ({
      id: `m-${i}`,
      cbor: new Uint8Array([9, i + 1]),
    }));
    await liveRoomsNs.sendFromClient(code, aliceWs, {
      t: "op",
      clientOpId: "move-20",
      changes: moveChanges,
    });
    await liveRoomsNs.flush(code);
    expect(handle.state.sqlAdapter.rowsWritten).toBeLessThanOrEqual(2);
    aliceWs.drainMessages();

    // 5. Dedup survives hibernation restart without double-applying or rebroadcasting
    liveRoomsNs.simulateRestart(code);
    bobWs.drainMessages();
    await liveRoomsNs.sendFromClient(code, aliceWs, {
      t: "op",
      clientOpId: "stroke-5",
      changes: [{ id: "s-5", cbor: new Uint8Array([99]) }],
    });
    expect(aliceWs.drainMessages()[0]).toEqual({ t: "ack", clientOpId: "stroke-5", seq: 6 });
    expect(bobWs.drainMessages()).toHaveLength(0);

    // 6. Catch-up with sinceSeq inside a multi-op batch returns only ops with seq > sinceSeq
    await liveRoomsNs.closeFromClient(code, bobWs);
    const bobCatchUp = await connectWs(code, "bob", 7);
    const welcome = bobCatchUp.drainMessages()[0] as Extract<ServerMessage, { t: "welcome" }>;
    expect(welcome.catchUp).toBe(true);
    expect(welcome.ops?.map((o) => o.seq)).toEqual([8, 9, 10, 11]);
  });

  it("loses zero strokes on crash before flush when client resends from outbox", async () => {
    const createRes = await req("POST", "/v1/live/rooms", "alice", {
      title: "Crash Recovery",
      readOnly: false,
    });
    const { code } = (await createRes.json()) as { code: string };
    const aliceWs = await connectWs(code, "alice");
    const bobWs = await connectWs(code, "bob");
    aliceWs.drainMessages();
    bobWs.drainMessages();

    // Alice draws stroke (broadcast to Bob, NOT flushed yet, NO ack sent)
    await liveRoomsNs.sendFromClient(code, aliceWs, {
      t: "op",
      clientOpId: "unacked-1",
      changes: [{ id: "obj-u1", cbor: new Uint8Array([42, 43]) }],
    });
    expect(bobWs.drainMessages().filter((m) => m.t === "op")).toHaveLength(1);
    expect(aliceWs.drainMessages()).toHaveLength(0);

    // Simulate hard DO crash/eviction before flush completes
    liveRoomsNs.simulateRestart(code);

    // Alice resends unacked op from outbox after reconnect -> persisted & acked!
    await liveRoomsNs.sendFromClient(code, aliceWs, {
      t: "op",
      clientOpId: "unacked-1",
      changes: [{ id: "obj-u1", cbor: new Uint8Array([42, 43]) }],
    });
    await liveRoomsNs.flush(code);
    expect(aliceWs.drainMessages()[0]).toEqual({ t: "ack", clientOpId: "unacked-1", seq: 1 });

    // Late joiner sees the recovered stroke in welcome.objects
    await liveRoomsNs.closeFromClient(code, bobWs);
    const bobLate = await connectWs(code, "bob");
    const lateWelcome = bobLate.drainMessages()[0] as Extract<ServerMessage, { t: "welcome" }>;
    expect(lateWelcome.objects?.some((o) => o.id === "obj-u1")).toBe(true);
  });

  it("reads legacy objects, legacy single-op rows, and legacy client_ops seamlessly", async () => {
    const createRes = await req("POST", "/v1/live/rooms", "alice", {
      title: "Legacy Upgrade",
      readOnly: false,
    });
    const { code } = (await createRes.json()) as { code: string };
    const handle = liveRoomsNs.rooms.get(code)!;

    // Seed legacy tables directly into SQLite before simulated wake
    const { encodeOpPayload } = await import("../src/collab/protocol");
    handle.state.sqlAdapter.exec(
      "CREATE TABLE objects (id TEXT PRIMARY KEY, cbor BLOB NOT NULL)",
    );
    handle.state.sqlAdapter.exec(
      "INSERT INTO objects (id, cbor) VALUES (?, ?)",
      "legacy-obj-1",
      new Uint8Array([7, 8, 9]),
    );
    handle.state.sqlAdapter.exec(
      "CREATE TABLE client_ops (client_op_id TEXT PRIMARY KEY, user_id TEXT NOT NULL, seq INTEGER NOT NULL)",
    );
    handle.state.sqlAdapter.exec(
      "INSERT INTO client_ops (client_op_id, user_id, seq) VALUES (?, ?, ?)",
      "legacy-op-1",
      "user_alice",
      1,
    );
    handle.state.sqlAdapter.exec(
      "INSERT INTO ops (seq, user_id, payload, ts) VALUES (?, ?, ?, ?)",
      1,
      "user_alice",
      encodeOpPayload({ changes: [{ id: "legacy-obj-1", cbor: new Uint8Array([7, 8, 9]) }] }),
      now,
    );
    liveRoomsNs.simulateRestart(code);

    const aliceWs = await connectWs(code, "alice");
    const welcome = aliceWs.drainMessages()[0] as Extract<ServerMessage, { t: "welcome" }>;
    expect(welcome.seq).toBe(1);
    expect(welcome.objects).toEqual([{ id: "legacy-obj-1", cbor: new Uint8Array([7, 8, 9]) }]);

    // Legacy clientOpId still deduplicates
    await liveRoomsNs.sendFromClient(code, aliceWs, {
      t: "op",
      clientOpId: "legacy-op-1",
      changes: [{ id: "legacy-obj-1", cbor: new Uint8Array([1]) }],
    });
    expect(aliceWs.drainMessages()[0]).toEqual({ t: "ack", clientOpId: "legacy-op-1", seq: 1 });
  });

  it("validates and relays buffered cursor paths ephemerally", async () => {
    const createRes = await req("POST", "/v1/live/rooms", "alice", {
      title: "Cursor Path Room",
      readOnly: false,
    });
    const { code } = (await createRes.json()) as { code: string };
    const aliceWs = await connectWs(code, "alice");
    const bobWs = await connectWs(code, "bob");
    aliceWs.drainMessages();
    bobWs.drainMessages();

    const path = new Uint8Array(32); // 2 float64 (x, y) pairs
    const dv = new DataView(path.buffer);
    dv.setFloat64(0, 10, true);
    dv.setFloat64(8, 20, true);
    dv.setFloat64(16, 50, true);
    dv.setFloat64(24, 60, true);

    await liveRoomsNs.sendFromClient(code, aliceWs, {
      t: "cursor",
      x: 50,
      y: 60,
      tool: 0,
      path,
    });
    const relayed = bobWs.drainMessages()[0];
    expect(relayed).toEqual({
      t: "cursor",
      userId: "user_alice",
      x: 50,
      y: 60,
      tool: 0,
      path,
    });

    // Reject bad byte length, NaN, and oversized path (> 512 bytes)
    expect(() =>
      decodeClientMessage(
        encodeClientMessage({ t: "cursor", x: 0, y: 0, tool: 0, path: new Uint8Array(10) }),
        1024,
      ),
    ).toThrow(ProtocolError);

    const nanPath = new Uint8Array(16);
    new DataView(nanPath.buffer).setFloat64(0, Number.NaN, true);
    expect(() =>
      decodeClientMessage(
        encodeClientMessage({ t: "cursor", x: 0, y: 0, tool: 0, path: nanPath }),
        1024,
      ),
    ).toThrow(ProtocolError);

    expect(() =>
      decodeClientMessage(
        encodeClientMessage({ t: "cursor", x: 0, y: 0, tool: 0, path: new Uint8Array(528) }),
        2048,
      ),
    ).toThrow(ProtocolError);
  });
});

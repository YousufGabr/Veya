import { generateKeyPair, SignJWT, jwtVerify } from "jose";
import { beforeEach, describe, expect, it, vi } from "vitest";
import { claimsFromPayload, type AuthClaims, type TokenVerifier } from "../src/auth";
import { INVITE_CODE_RE, type Env } from "../src/env";
import { createApp } from "../src/index";
import { SlidingWindowRateLimiter } from "../src/rateLimit";
import { S3ObjectStore } from "../src/storage";
import { InMemoryRepo } from "./helpers/inMemoryRepo";
import { InMemoryObjectStore } from "./helpers/inMemoryStore";

const TEST_ENV: Env = {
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
  MONGODB_URI: "mongodb://unused-in-unit-tests",
  S3_ACCESS_KEY_ID: "test-key-id",
  S3_SECRET_ACCESS_KEY: "test-secret-key",
};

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
  dave: {
    userId: "user_dave",
    displayName: "Dave",
    email: "dave@example.com",
    avatarUrl: "https://cdn.example.com/dave.png",
  },
};

function makeHash(char: string): string {
  return char.repeat(64);
}

describe("Whiteboard Cloudflare Worker API", () => {
  let repo: InMemoryRepo;
  let store: InMemoryObjectStore;
  let rateLimiter: SlidingWindowRateLimiter;
  let app: ReturnType<typeof createApp>;

  beforeEach(() => {
    repo = new InMemoryRepo();
    store = new InMemoryObjectStore();
    rateLimiter = new SlidingWindowRateLimiter();

    const verifier: TokenVerifier = {
      async verify(token: string): Promise<AuthClaims> {
        const claims = USERS[token];
        if (claims) return claims;
        if (token.startsWith("user_")) {
          const n = token.slice(5);
          return {
            userId: token,
            displayName: `User ${n}`,
            email: `u${n}@example.com`,
            avatarUrl: "",
          };
        }
        const { HttpError } = await import("../src/env");
        throw new HttpError(401, "unauthorized", "Invalid or expired token");
      },
    };

    app = createApp({
      verifier,
      getRepo: async () => repo,
      getStore: () => store,
      rateLimiter,
    });
  });

  async function req(
    method: string,
    path: string,
    opts: { token?: string; body?: unknown; env?: Partial<Env>; headers?: Record<string, string> } = {},
  ): Promise<Response> {
    const headers: Record<string, string> = { ...(opts.headers ?? {}) };
    if (opts.token !== undefined) {
      headers.Authorization = `Bearer ${opts.token}`;
    }
    let body: string | undefined;
    if (opts.body !== undefined) {
      headers["Content-Type"] = "application/json";
      body = JSON.stringify(opts.body);
    }
    const env: Env = { ...TEST_ENV, ...(opts.env ?? {}) };
    return app.fetch(new Request(`https://api.example.test${path}`, { method, headers, body }), env);
  }

  async function createGroup(token: string, name: string) {
    const res = await req("POST", "/v1/groups", { token, body: { name } });
    expect(res.status).toBe(201);
    const data = (await res.json()) as { group: { id: string; name: string; ownerId: string; myRole: string; memberCount: number; boardCount: number } };
    return data.group;
  }

  async function createAndJoinInvite(ownerToken: string, groupId: string, joinToken: string, body: Record<string, unknown> = {}) {
    const invRes = await req("POST", `/v1/groups/${groupId}/invites`, { token: ownerToken, body });
    expect(invRes.status).toBe(201);
    const { invite } = (await invRes.json()) as { invite: { code: string; joinUrl: string } };
    const joinRes = await req("POST", `/v1/invites/${invite.code}/join`, { token: joinToken });
    return { invite, joinRes };
  }

  async function shareBoard(
    token: string,
    groupId: string,
    opts: {
      sharedBoardId?: string;
      sourceBoardId?: string;
      title: string;
      manifestSize?: number;
      thumbnailSize?: number;
      assets?: Array<{ hash: string; mime: string; size: number }>;
    },
  ) {
    const manifestSize = opts.manifestSize ?? 1024;
    const thumbnailSize = opts.thumbnailSize ?? 256;
    const assets = opts.assets ?? [];

    const prepRes = await req("POST", `/v1/groups/${groupId}/boards/prepare`, {
      token,
      body: {
        sharedBoardId: opts.sharedBoardId,
        sourceBoardId: opts.sourceBoardId ?? "local-board-1",
        title: opts.title,
        manifestSize,
        thumbnailSize,
        assets,
      },
    });
    expect(prepRes.status).toBe(200);
    const prep = (await prepRes.json()) as {
      sharedBoardId: string;
      version: number;
      manifestUpload: { key: string; url: string; contentType: string; contentLength: number };
      thumbnailUpload: { key: string; url: string; contentType: string; contentLength: number } | null;
      assetUploads: Array<{ hash: string; key: string; url: string; contentType: string; contentLength: number }>;
      existingAssetHashes: string[];
    };

    // Simulate direct PUT uploads to B2
    store.putSimulated(prep.manifestUpload.key, manifestSize, "application/octet-stream");
    if (prep.thumbnailUpload) {
      store.putSimulated(prep.thumbnailUpload.key, thumbnailSize, "image/png");
    }
    for (const a of prep.assetUploads) {
      store.putSimulated(a.key, a.contentLength, a.contentType);
    }

    const commitRes = await req("POST", `/v1/groups/${groupId}/boards/commit`, {
      token,
      body: {
        sharedBoardId: prep.sharedBoardId,
        sourceBoardId: opts.sourceBoardId ?? "local-board-1",
        title: opts.title,
        version: prep.version,
        manifestKey: prep.manifestUpload.key,
        manifestSize,
        thumbnailKey: prep.thumbnailUpload?.key ?? null,
        thumbnailSize,
        assets,
      },
    });
    expect([200, 201]).toContain(commitRes.status);
    const committed = (await commitRes.json()) as { board: { id: string; version: number; likeCount: number; likedByMe: boolean; title: string; sizeBytes: number; thumbnailUrl: string | null } };
    return { prep, board: committed.board, commitStatus: commitRes.status };
  }

  it("serves public health endpoint with security headers", async () => {
    const res = await req("GET", "/v1/health");
    expect(res.status).toBe(200);
    expect(await res.json()).toEqual({ ok: true, version: "1.0.0" });
    expect(res.headers.get("x-content-type-options")).toBe("nosniff");
    expect(res.headers.get("x-frame-options")).toBe("DENY");
    expect(res.headers.get("cache-control")).toBe("no-store");
  });

  it("rejects missing, malformed, and invalid JWT tokens", async () => {
    expect((await req("GET", "/v1/me")).status).toBe(401);
    expect((await req("GET", "/v1/me", { headers: { Authorization: "Basic abc" } })).status).toBe(401);
    const bad = await req("GET", "/v1/me", { token: "not-a-valid-token" });
    expect(bad.status).toBe(401);
    const json = (await bad.json()) as { error: { code: string } };
    expect(json.error.code).toBe("unauthorized");
  });

  it("validates real RS256 JWT claims and rejects missing sub", async () => {
    const { publicKey, privateKey } = await generateKeyPair("RS256");
    const jwt = await new SignJWT({
      name: "Ada Lovelace",
      email: "ada@example.com",
      picture: "https://cdn.example.com/ada.png",
    })
      .setProtectedHeader({ alg: "RS256" })
      .setSubject("user_ada")
      .setIssuer(TEST_ENV.CLERK_ISSUER)
      .setExpirationTime("1h")
      .sign(privateKey);

    const { payload } = await jwtVerify(jwt, publicKey, {
      issuer: TEST_ENV.CLERK_ISSUER,
      algorithms: ["RS256"],
    });
    expect(claimsFromPayload(payload)).toEqual({
      userId: "user_ada",
      displayName: "Ada Lovelace",
      email: "ada@example.com",
      avatarUrl: "https://cdn.example.com/ada.png",
    });

    expect(() => claimsFromPayload({ name: "No Sub" })).toThrow();
    expect(claimsFromPayload({ sub: "u1", picture: "javascript:alert(1)" }).avatarUrl).toBe("");
  });

  it("upserts profile, returns configured limits, and preserves custom displayName", async () => {
    const get1 = await req("GET", "/v1/me", { token: "alice" });
    expect(get1.status).toBe(200);
    const d1 = (await get1.json()) as { user: Record<string, unknown> };
    expect(d1.user.id).toBe("user_alice");
    expect(d1.user.displayName).toBe("Alice");
    expect(d1.user.storageLimitBytes).toBe(524288000);
    expect(d1.user.maxBoardBytes).toBe(26214400);
    expect(typeof d1.user.createdAt).toBe("number");

    const bad = await req("PATCH", "/v1/me", { token: "alice", body: { displayName: "   " } });
    expect(bad.status).toBe(400);

    const patch = await req("PATCH", "/v1/me", { token: "alice", body: { displayName: "Alice W." } });
    expect(patch.status).toBe(200);
    expect(((await patch.json()) as { user: { displayName: string } }).user.displayName).toBe("Alice W.");

    const get2 = await req("GET", "/v1/me", { token: "alice" });
    expect(((await get2.json()) as { user: { displayName: string } }).user.displayName).toBe("Alice W.");
  });

  it("supports groups CRUD and enforces 50-group cap", async () => {
    const group = await createGroup("alice", "Design Team");
    expect(group.myRole).toBe("owner");
    expect(group.memberCount).toBe(1);

    // Non-member cannot read
    expect((await req("GET", `/v1/groups/${group.id}`, { token: "bob" })).status).toBe(403);

    // Rename
    const rename = await req("PATCH", `/v1/groups/${group.id}`, { token: "alice", body: { name: "Product Design" } });
    expect(rename.status).toBe(200);
    expect(((await rename.json()) as { group: { name: string } }).group.name).toBe("Product Design");

    // 49 more groups succeed, 51st fails
    for (let i = 0; i < 49; i++) {
      await createGroup("alice", `Group ${i}`);
    }
    const over = await req("POST", "/v1/groups", { token: "alice", body: { name: "Too Many" } });
    expect(over.status).toBe(409);
    expect(((await over.json()) as { error: { code: string } }).error.code).toBe("quota_exceeded");
  });

  it("enforces full owner/admin/member RBAC matrix", async () => {
    const group = await createGroup("alice", "RBAC Group");
    await createAndJoinInvite("alice", group.id, "bob");
    await createAndJoinInvite("alice", group.id, "carol");
    await createAndJoinInvite("alice", group.id, "dave");

    // Promote bob to admin
    expect(
      (await req("PATCH", `/v1/groups/${group.id}/members/user_bob`, { token: "carol", body: { role: "admin" } })).status,
    ).toBe(403);
    expect(
      (await req("PATCH", `/v1/groups/${group.id}/members/user_bob`, { token: "alice", body: { role: "admin" } })).status,
    ).toBe(200);

    // Member (carol) cannot rename, invite, remove, or delete group
    expect((await req("PATCH", `/v1/groups/${group.id}`, { token: "carol", body: { name: "Nope" } })).status).toBe(403);
    expect((await req("GET", `/v1/groups/${group.id}/invites`, { token: "carol" })).status).toBe(403);
    expect((await req("POST", `/v1/groups/${group.id}/invites`, { token: "carol", body: {} })).status).toBe(403);
    expect((await req("DELETE", `/v1/groups/${group.id}/members/user_dave`, { token: "carol" })).status).toBe(403);
    expect((await req("DELETE", `/v1/groups/${group.id}`, { token: "carol" })).status).toBe(403);

    // Admin (bob) can rename & create invite, but cannot delete group, change roles, remove owner, or remove another admin
    expect((await req("PATCH", `/v1/groups/${group.id}`, { token: "bob", body: { name: "Renamed by Admin" } })).status).toBe(200);
    expect((await req("POST", `/v1/groups/${group.id}/invites`, { token: "bob", body: {} })).status).toBe(201);
    expect((await req("DELETE", `/v1/groups/${group.id}`, { token: "bob" })).status).toBe(403);
    expect((await req("DELETE", `/v1/groups/${group.id}/members/user_alice`, { token: "bob" })).status).toBe(403);
    expect(
      (await req("PATCH", `/v1/groups/${group.id}/members/user_carol`, { token: "bob", body: { role: "admin" } })).status,
    ).toBe(403);

    // Promote carol to admin too -> bob (admin) cannot remove carol (admin)
    await req("PATCH", `/v1/groups/${group.id}/members/user_carol`, { token: "alice", body: { role: "admin" } });
    expect((await req("DELETE", `/v1/groups/${group.id}/members/user_carol`, { token: "bob" })).status).toBe(403);

    // Admin (bob) CAN remove regular member (dave)
    expect((await req("DELETE", `/v1/groups/${group.id}/members/user_dave`, { token: "bob" })).status).toBe(204);

    // Owner cannot leave
    expect((await req("POST", `/v1/groups/${group.id}/leave`, { token: "alice" })).status).toBe(409);

    // Admin CAN leave
    expect((await req("POST", `/v1/groups/${group.id}/leave`, { token: "bob" })).status).toBe(204);

    // Owner deletes group
    expect((await req("DELETE", `/v1/groups/${group.id}`, { token: "alice" })).status).toBe(204);
    expect((await req("GET", `/v1/groups/${group.id}`, { token: "alice" })).status).toBe(404);
  });

  it("handles invite CSPRNG format, expiry, revocation, maxUses, and 100-member cap", async () => {
    const group = await createGroup("alice", "Study Hall");

    // Create invite
    const createRes = await req("POST", `/v1/groups/${group.id}/invites`, {
      token: "alice",
      body: { expiresInHours: 24, maxUses: 1 },
    });
    expect(createRes.status).toBe(201);
    const { invite } = (await createRes.json()) as { invite: { code: string; joinUrl: string } };
    expect(invite.code).toMatch(INVITE_CODE_RE);
    expect(invite.joinUrl).toBe(`whiteboard://join/${invite.code}`);

    // Normalize without dash & lowercase
    const compact = invite.code.replace("-", "").toLowerCase();
    const j1 = await req("POST", `/v1/invites/${compact}/join`, { token: "bob" });
    expect(j1.status).toBe(200);
    expect(((await j1.json()) as { alreadyMember: boolean }).alreadyMember).toBe(false);

    // Exceed maxUses
    const j2 = await req("POST", `/v1/invites/${invite.code}/join`, { token: "carol" });
    expect(j2.status).toBe(409);

    // Revoke invite
    expect((await req("DELETE", `/v1/groups/${group.id}/invites/${invite.code}`, { token: "alice" })).status).toBe(204);
    const jRev = await req("POST", `/v1/invites/${invite.code}/join`, { token: "dave" });
    expect(jRev.status).toBe(409);

    // Expired invite
    const expRes = await req("POST", `/v1/groups/${group.id}/invites`, {
      token: "alice",
      body: { expiresInHours: 1, maxUses: 10 },
    });
    const expInvite = ((await expRes.json()) as { invite: { code: string } }).invite;
    repo.invites.get(expInvite.code)!.expiresAt = Date.now() - 1000;
    expect((await req("POST", `/v1/invites/${expInvite.code}/join`, { token: "carol" })).status).toBe(409);

    // Already member does not consume use
    const reInviteRes = await req("POST", `/v1/groups/${group.id}/invites`, {
      token: "alice",
      body: { expiresInHours: 24, maxUses: 1 },
    });
    const reInvite = ((await reInviteRes.json()) as { invite: { code: string } }).invite;
    const jAlready = await req("POST", `/v1/invites/${reInvite.code}/join`, { token: "bob" });
    expect(jAlready.status).toBe(200);
    expect(((await jAlready.json()) as { alreadyMember: boolean }).alreadyMember).toBe(true);
    expect(repo.invites.get(reInvite.code)!.usedCount).toBe(0);

    // 100-member cap (alice + bob = 2 already; 98 more succeed, 99th fails)
    const capInviteRes = await req("POST", `/v1/groups/${group.id}/invites`, {
      token: "alice",
      body: { expiresInHours: 24, maxUses: 200 },
    });
    const capCode = ((await capInviteRes.json()) as { invite: { code: string } }).invite.code;
    for (let i = 1; i <= 98; i++) {
      const r = await req("POST", `/v1/invites/${capCode}/join`, {
        token: `user_m${i}`,
        headers: { "cf-connecting-ip": `10.0.0.${i}` },
      });
      expect(r.status).toBe(200);
    }
    const over = await req("POST", `/v1/invites/${capCode}/join`, {
      token: "user_overflow",
      headers: { "cf-connecting-ip": "10.0.1.1" },
    });
    expect(over.status).toBe(409);
    expect(((await over.json()) as { error: { code: string } }).error.code).toBe("quota_exceeded");
  });

  it("deduplicates SHA-256 assets across multi-group share, updates, and GC on delete", async () => {
    const g1 = await createGroup("alice", "Group One");
    const g2 = await createGroup("alice", "Group Two");
    const hashA = makeHash("a");
    const hashB = makeHash("b");

    // Share to Group 1 with asset A
    const first = await shareBoard("alice", g1.id, {
      title: "Architecture",
      assets: [{ hash: hashA, mime: "image/png", size: 2048 }],
    });
    expect(first.prep.assetUploads.map((u) => u.hash)).toEqual([hashA]);
    expect(first.prep.existingAssetHashes).toEqual([]);
    expect(repo.assetRefs.get(hashA)?.refCount).toBe(1);
    expect(store.objects.has(`assets/${hashA}`)).toBe(true);

    // Share same asset A to Group 2 -> deduped, zero asset PUTs
    const second = await shareBoard("alice", g2.id, {
      title: "Architecture Copy",
      assets: [{ hash: hashA, mime: "image/png", size: 2048 }],
    });
    expect(second.prep.assetUploads).toEqual([]);
    expect(second.prep.existingAssetHashes).toEqual([hashA]);
    expect(repo.assetRefs.get(hashA)?.refCount).toBe(2);

    // Update Group 1 board: keep A, add B -> only B uploaded, version -> 2, old v1 manifest/thumb deleted
    const oldManifest = first.prep.manifestUpload.key;
    const oldThumb = first.prep.thumbnailUpload!.key;
    const updated = await shareBoard("alice", g1.id, {
      sharedBoardId: first.board.id,
      title: "Architecture v2",
      assets: [
        { hash: hashA, mime: "image/png", size: 2048 },
        { hash: hashB, mime: "application/pdf", size: 4096 },
      ],
    });
    expect(updated.board.version).toBe(2);
    expect(updated.commitStatus).toBe(200);
    expect(updated.prep.existingAssetHashes).toEqual([hashA]);
    expect(updated.prep.assetUploads.map((u) => u.hash)).toEqual([hashB]);
    expect(store.objects.has(oldManifest)).toBe(false);
    expect(store.objects.has(oldThumb)).toBe(false);
    expect(repo.assetRefs.get(hashA)?.refCount).toBe(2);
    expect(repo.assetRefs.get(hashB)?.refCount).toBe(1);

    // Delete Group 1 board -> A still refCount 1 (kept in S3!), B refCount 0 (GC'd from S3!)
    expect((await req("DELETE", `/v1/groups/${g1.id}/boards/${first.board.id}`, { token: "alice" })).status).toBe(204);
    expect(repo.assetRefs.get(hashA)?.refCount).toBe(1);
    expect(store.objects.has(`assets/${hashA}`)).toBe(true);
    expect(repo.assetRefs.has(hashB)).toBe(false);
    expect(store.objects.has(`assets/${hashB}`)).toBe(false);

    // Delete Group 2 board -> A refCount 0 (GC'd from S3!)
    expect((await req("DELETE", `/v1/groups/${g2.id}/boards/${second.board.id}`, { token: "alice" })).status).toBe(204);
    expect(repo.assetRefs.has(hashA)).toBe(false);
    expect(store.objects.has(`assets/${hashA}`)).toBe(false);
  });

  it("enforces MIME allowlist, size quotas, HEAD verification, and stale version conflicts", async () => {
    const group = await createGroup("alice", "Quotas");

    // Disallowed MIME
    const badMime = await req("POST", `/v1/groups/${group.id}/boards/prepare`, {
      token: "alice",
      body: {
        sourceBoardId: "b1",
        title: "Bad MIME",
        manifestSize: 100,
        assets: [{ hash: makeHash("c"), mime: "application/x-msdownload", size: 50 }],
      },
    });
    expect(badMime.status).toBe(400);

    // Asset > MAX_ASSET_BYTES
    const bigAsset = await req("POST", `/v1/groups/${group.id}/boards/prepare`, {
      token: "alice",
      body: {
        sourceBoardId: "b1",
        title: "Big Asset",
        manifestSize: 100,
        assets: [{ hash: makeHash("c"), mime: "image/png", size: 16 * 1024 * 1024 }],
      },
    });
    expect(bigAsset.status).toBe(413);
    expect(((await bigAsset.json()) as { error: { code: string } }).error.code).toBe("too_large");

    // User storage quota
    const quotaFail = await req("POST", `/v1/groups/${group.id}/boards/prepare`, {
      token: "alice",
      env: { MAX_USER_STORAGE_BYTES: "500" },
      body: {
        sourceBoardId: "b1",
        title: "Over Quota",
        manifestSize: 1000,
        thumbnailSize: 0,
      },
    });
    expect(quotaFail.status).toBe(413);
    expect(((await quotaFail.json()) as { error: { code: string } }).error.code).toBe("quota_exceeded");

    // HEAD mismatch on commit
    const prepRes = await req("POST", `/v1/groups/${group.id}/boards/prepare`, {
      token: "alice",
      body: {
        sourceBoardId: "b1",
        title: "Mismatch",
        manifestSize: 1024,
        thumbnailSize: 0,
      },
    });
    const prep = (await prepRes.json()) as { sharedBoardId: string; version: number; manifestUpload: { key: string } };
    // Upload wrong size!
    store.putSimulated(prep.manifestUpload.key, 999, "application/octet-stream");
    const badCommit = await req("POST", `/v1/groups/${group.id}/boards/commit`, {
      token: "alice",
      body: {
        sharedBoardId: prep.sharedBoardId,
        sourceBoardId: "b1",
        title: "Mismatch",
        version: 1,
        manifestKey: prep.manifestUpload.key,
        manifestSize: 1024,
        thumbnailKey: null,
        thumbnailSize: 0,
      },
    });
    expect(badCommit.status).toBe(400);

    // Fix size and commit -> succeeds
    store.putSimulated(prep.manifestUpload.key, 1024, "application/octet-stream");
    const okCommit = await req("POST", `/v1/groups/${group.id}/boards/commit`, {
      token: "alice",
      body: {
        sharedBoardId: prep.sharedBoardId,
        sourceBoardId: "b1",
        title: "Mismatch",
        version: 1,
        manifestKey: prep.manifestUpload.key,
        manifestSize: 1024,
        thumbnailKey: null,
        thumbnailSize: 0,
      },
    });
    expect(okCommit.status).toBe(201);

    // Stale version conflict
    const stale = await req("POST", `/v1/groups/${group.id}/boards/commit`, {
      token: "alice",
      body: {
        sharedBoardId: prep.sharedBoardId,
        sourceBoardId: "b1",
        title: "Mismatch",
        version: 1,
        manifestKey: `boards/${prep.sharedBoardId}/v1.wbshare`,
        manifestSize: 1024,
        thumbnailKey: null,
        thumbnailSize: 0,
      },
    });
    expect(stale.status).toBe(409);
  });

  it("supports atomic idempotent likes, Liked-by pagination, Most Liked sort, and search", async () => {
    const group = await createGroup("alice", "Showcase");
    await createAndJoinInvite("alice", group.id, "bob");
    await createAndJoinInvite("alice", group.id, "carol");

    vi.useFakeTimers();
    try {
      vi.setSystemTime(1_700_000_001_000);
      const b1 = await shareBoard("alice", group.id, { title: "Zebra Notes (v1)" });
      vi.setSystemTime(1_700_000_002_000);
      const b2 = await shareBoard("alice", group.id, { title: "Alpha Sketch" });

      // Concurrent duplicate likes from Bob -> still count = 1
      const results = await Promise.all(
        Array.from({ length: 10 }, () =>
          req("PUT", `/v1/groups/${group.id}/boards/${b1.board.id}/like`, { token: "bob" }),
        ),
      );
      for (const r of results) {
        expect(r.status).toBe(200);
      }
      const afterBob = (await results[0]!.json()) as { liked: boolean; likeCount: number };
      expect(afterBob).toEqual({ liked: true, likeCount: 1 });

      vi.setSystemTime(1_700_000_003_000);
      await req("PUT", `/v1/groups/${group.id}/boards/${b1.board.id}/like`, { token: "carol" });
      vi.setSystemTime(1_700_000_004_000);
      await req("PUT", `/v1/groups/${group.id}/boards/${b1.board.id}/like`, { token: "alice" });
      await req("PUT", `/v1/groups/${group.id}/boards/${b2.board.id}/like`, { token: "alice" });

      // Sort by likes
      const byLikes = await req("GET", `/v1/groups/${group.id}/boards?sort=likes`, { token: "bob" });
      const likesList = ((await byLikes.json()) as { boards: Array<{ id: string; likeCount: number; likedByMe: boolean }> }).boards;
      expect(likesList.map((b) => b.id)).toEqual([b1.board.id, b2.board.id]);
      expect(likesList[0]!.likeCount).toBe(3);
      expect(likesList[0]!.likedByMe).toBe(true);
      expect(likesList[1]!.likedByMe).toBe(false);

      // Sort by name
      const byName = await req("GET", `/v1/groups/${group.id}/boards?sort=name`, { token: "bob" });
      const nameList = ((await byName.json()) as { boards: Array<{ id: string }> }).boards;
      expect(nameList.map((b) => b.id)).toEqual([b2.board.id, b1.board.id]);

      // Search with regex metacharacters
      const searched = await req("GET", `/v1/groups/${group.id}/boards?q=${encodeURIComponent("(v1)")}`, { token: "bob" });
      const searchList = ((await searched.json()) as { boards: Array<{ id: string }> }).boards;
      expect(searchList.map((b) => b.id)).toEqual([b1.board.id]);

      // Liked-by pagination (newest first: alice, carol, bob)
      const p1Res = await req("GET", `/v1/groups/${group.id}/boards/${b1.board.id}/likes?limit=2`, { token: "bob" });
      const p1 = (await p1Res.json()) as { likers: Array<{ userId: string }>; nextCursor: string | null };
      expect(p1.likers.map((l) => l.userId)).toEqual(["user_alice", "user_carol"]);
      expect(p1.nextCursor).not.toBeNull();

      const p2Res = await req("GET", `/v1/groups/${group.id}/boards/${b1.board.id}/likes?limit=2&cursor=${encodeURIComponent(p1.nextCursor!)}`, { token: "bob" });
      const p2 = (await p2Res.json()) as { likers: Array<{ userId: string }>; nextCursor: string | null };
      expect(p2.likers.map((l) => l.userId)).toEqual(["user_bob"]);
      expect(p2.nextCursor).toBeNull();

      // Atomic idempotent unlike
      const u1 = await req("DELETE", `/v1/groups/${group.id}/boards/${b1.board.id}/like`, { token: "bob" });
      expect(await u1.json()).toEqual({ liked: false, likeCount: 2 });
      const u2 = await req("DELETE", `/v1/groups/${group.id}/boards/${b1.board.id}/like`, { token: "bob" });
      expect(await u2.json()).toEqual({ liked: false, likeCount: 2 });

      // Download endpoint includes presigned URLs & accurate likedByMe
      const dl = await req("GET", `/v1/groups/${group.id}/boards/${b1.board.id}/download`, { token: "alice" });
      expect(dl.status).toBe(200);
      const dlData = (await dl.json()) as { manifestUrl: string; thumbnailUrl: string | null; board: { likedByMe: boolean } };
      expect(dlData.manifestUrl).toContain("method=GET");
      expect(dlData.thumbnailUrl).toContain("method=GET");
      expect(dlData.board.likedByMe).toBe(true);
    } finally {
      vi.useRealTimers();
    }
  });

  it("cleans up owned groups, shared boards, likes, likeCount, storage, and assets on DELETE /v1/me", async () => {
    const hashShared = makeHash("1");
    const hashAliceOnly = makeHash("2");

    const aliceGroup = await createGroup("alice", "Alice Group");
    await createAndJoinInvite("alice", aliceGroup.id, "bob");
    const bobGroup = await createGroup("bob", "Bob Group");
    await createAndJoinInvite("bob", bobGroup.id, "alice");

    // Bob shares a board into Alice's group (uses hashShared)
    await shareBoard("bob", aliceGroup.id, {
      title: "Bob in Alice Group",
      manifestSize: 1000,
      thumbnailSize: 0,
      assets: [{ hash: hashShared, mime: "image/png", size: 500 }],
    });

    // Alice shares a board into Bob's group (uses hashAliceOnly)
    const aliceInBob = await shareBoard("alice", bobGroup.id, {
      title: "Alice in Bob Group",
      manifestSize: 2000,
      thumbnailSize: 0,
      assets: [{ hash: hashAliceOnly, mime: "image/png", size: 700 }],
    });

    // Bob shares a board in his own group and Alice likes it
    const bobBoard = await shareBoard("bob", bobGroup.id, {
      title: "Bob Own Board",
      manifestSize: 1000,
      thumbnailSize: 0,
      assets: [{ hash: hashShared, mime: "image/png", size: 500 }],
    });
    await req("PUT", `/v1/groups/${bobGroup.id}/boards/${bobBoard.board.id}/like`, { token: "alice" });
    await req("PUT", `/v1/groups/${bobGroup.id}/boards/${bobBoard.board.id}/like`, { token: "bob" });

    // Delete Alice's account
    const del = await req("DELETE", "/v1/me", { token: "alice" });
    expect(del.status).toBe(204);

    // Alice & Alice's group are gone
    expect(repo.users.has("user_alice")).toBe(false);
    expect(repo.groups.has(aliceGroup.id)).toBe(false);
    // Alice's board in Bob's group is gone & its exclusive asset is GC'd
    expect(repo.boards.has(aliceInBob.board.id)).toBe(false);
    expect(repo.assetRefs.has(hashAliceOnly)).toBe(false);
    expect(store.objects.has(`assets/${hashAliceOnly}`)).toBe(false);
    // Shared asset kept because Bob's own board still references it
    expect(repo.assetRefs.get(hashShared)?.refCount).toBe(1);
    expect(store.objects.has(`assets/${hashShared}`)).toBe(true);
    // Bob's board likeCount decremented from 2 -> 1
    expect(repo.boards.get(bobBoard.board.id)?.likeCount).toBe(1);
    // Bob's group memberCount decremented from 2 -> 1
    expect(repo.groups.get(bobGroup.id)?.memberCount).toBe(1);
    // Bob's storage refunded for deleted board in Alice's group
    expect(repo.users.get("user_bob")?.storageUsedBytes).toBe(1500);
  });

  it("rate limits invite join, board prepare, and likes", async () => {
    const group = await createGroup("alice", "Rate Limits");
    const invRes = await req("POST", `/v1/groups/${group.id}/invites`, { token: "alice", body: {} });
    const code = ((await invRes.json()) as { invite: { code: string } }).invite.code;

    // 10 invite joins allowed, 11th returns 429
    for (let i = 0; i < 10; i++) {
      const r = await req("POST", `/v1/invites/${code}/join`, { token: "bob" });
      expect(r.status).toBe(200);
    }
    const rlJoin = await req("POST", `/v1/invites/${code}/join`, { token: "bob" });
    expect(rlJoin.status).toBe(429);
    expect(rlJoin.headers.get("retry-after")).toBeTruthy();

    // 30 prepares allowed, 31st returns 429
    for (let i = 0; i < 30; i++) {
      const r = await req("POST", `/v1/groups/${group.id}/boards/prepare`, {
        token: "alice",
        body: { sourceBoardId: "b1", title: "RL", manifestSize: 100 },
      });
      expect(r.status).toBe(200);
    }
    const rlPrep = await req("POST", `/v1/groups/${group.id}/boards/prepare`, {
      token: "alice",
      body: { sourceBoardId: "b1", title: "RL", manifestSize: 100 },
    });
    expect(rlPrep.status).toBe(429);

    // 60 likes allowed, 61st returns 429
    const board = await shareBoard("bob", group.id, { title: "Like RL" });
    for (let i = 0; i < 60; i++) {
      const r = await req("PUT", `/v1/groups/${group.id}/boards/${board.board.id}/like`, { token: "bob" });
      expect(r.status).toBe(200);
    }
    const rlLike = await req("PUT", `/v1/groups/${group.id}/boards/${board.board.id}/like`, { token: "bob" });
    expect(rlLike.status).toBe(429);
  });

  it("signs S3 presigned PUT URLs including Content-Length and Content-Type via aws4fetch", async () => {
    const s3 = new S3ObjectStore(TEST_ENV);
    const putUrl = await s3.presignPut("assets/" + makeHash("f"), "image/png", 12345, 600);
    const parsedPut = new URL(putUrl);
    expect(parsedPut.origin).toBe("https://s3.us-west-004.backblazeb2.com");
    expect(parsedPut.searchParams.get("X-Amz-Expires")).toBe("600");
    const signedHeaders = parsedPut.searchParams.get("X-Amz-SignedHeaders") ?? "";
    expect(signedHeaders).toContain("content-length");
    expect(signedHeaders).toContain("content-type");
    expect(parsedPut.searchParams.get("X-Amz-Signature")).toBeTruthy();

    const getUrl = await s3.presignGet("boards/sbd_1/v1.wbshare", 600);
    const parsedGet = new URL(getUrl);
    expect(parsedGet.searchParams.get("X-Amz-Expires")).toBe("600");
    expect(parsedGet.searchParams.get("X-Amz-Signature")).toBeTruthy();
  });
});

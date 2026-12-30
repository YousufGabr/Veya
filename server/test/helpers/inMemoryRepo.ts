import { DEFAULT_DISPLAY_NAME, type AuthClaims } from "../../src/auth";
import type {
  AssetMetaInput,
  AssetRefDoc,
  BoardLikeDoc,
  BoardListItem,
  BoardSort,
  CloudRepo,
  CommitBoardInput,
  CommitBoardResult,
  DeleteAccountResult,
  DeleteBoardResult,
  DeleteGroupResult,
  GroupDoc,
  GroupMemberDoc,
  GroupRole,
  GroupWithRole,
  InviteDoc,
  JoinInviteResult,
  LikeCursor,
  LikeListItem,
  MemberWithProfile,
  SharedBoardDoc,
  UserDoc,
} from "../../src/db";
import { HttpError } from "../../src/env";

function makeMemberId(groupId: string, userId: string): string {
  return `${groupId}_${userId}`;
}

function makeLikeId(boardId: string, userId: string): string {
  return `${boardId}_${userId}`;
}

export class InMemoryRepo implements CloudRepo {
  readonly users = new Map<string, UserDoc>();
  readonly groups = new Map<string, GroupDoc>();
  readonly members = new Map<string, GroupMemberDoc>();
  readonly invites = new Map<string, InviteDoc>();
  readonly boards = new Map<string, SharedBoardDoc>();
  readonly likes = new Map<string, BoardLikeDoc>();
  readonly assetRefs = new Map<string, AssetRefDoc>();

  async upsertUserFromClaims(claims: AuthClaims, now: number): Promise<UserDoc> {
    const existing = this.users.get(claims.userId);
    if (existing) {
      const updated: UserDoc = {
        ...existing,
        displayName:
          existing.displayName === DEFAULT_DISPLAY_NAME &&
          claims.displayName !== DEFAULT_DISPLAY_NAME
            ? claims.displayName
            : existing.displayName,
        email: claims.email || existing.email,
        avatarUrl: claims.avatarUrl || existing.avatarUrl,
        updatedAt: now,
      };
      this.users.set(claims.userId, updated);
      return { ...updated };
    }
    const doc: UserDoc = {
      _id: claims.userId,
      displayName: claims.displayName,
      email: claims.email,
      avatarUrl: claims.avatarUrl,
      storageUsedBytes: 0,
      createdAt: now,
      updatedAt: now,
    };
    this.users.set(claims.userId, doc);
    return { ...doc };
  }

  async getUser(userId: string): Promise<UserDoc | null> {
    const u = this.users.get(userId);
    return u ? { ...u } : null;
  }

  async getUsersByIds(userIds: string[]): Promise<Map<string, UserDoc>> {
    const map = new Map<string, UserDoc>();
    for (const id of userIds) {
      const u = this.users.get(id);
      if (u) map.set(id, { ...u });
    }
    return map;
  }

  async updateUserDisplayName(
    userId: string,
    displayName: string,
    now: number,
  ): Promise<UserDoc | null> {
    const existing = this.users.get(userId);
    if (!existing) return null;
    const updated = { ...existing, displayName, updatedAt: now };
    this.users.set(userId, updated);
    return { ...updated };
  }

  private releaseBoardsAssetsAndFiles(boards: SharedBoardDoc[]): string[] {
    const keysToDelete: string[] = [];
    for (const board of boards) {
      keysToDelete.push(board.manifestKey);
      if (board.thumbnailKey) keysToDelete.push(board.thumbnailKey);
      for (const hash of board.assetHashes) {
        const ref = this.assetRefs.get(hash);
        if (!ref) continue;
        ref.refCount -= 1;
        if (ref.refCount <= 0) {
          this.assetRefs.delete(hash);
          keysToDelete.push(ref.objectKey);
        }
      }
    }
    return keysToDelete;
  }

  private decrementUserStorage(userId: string, bytes: number): void {
    const user = this.users.get(userId);
    if (!user || bytes <= 0) return;
    user.storageUsedBytes = Math.max(0, user.storageUsedBytes - bytes);
  }

  async deleteAccount(userId: string): Promise<DeleteAccountResult> {
    const keysToDelete: string[] = [];

    // 1. Delete owned groups
    const ownedGroups = [...this.groups.values()].filter((g) => g.ownerId === userId);
    for (const g of ownedGroups) {
      const res = await this.deleteGroup(g._id);
      keysToDelete.push(...res.keysToDelete);
    }

    // 2. Delete boards owned by user in other groups
    const otherBoards = [...this.boards.values()].filter((b) => b.ownerId === userId);
    for (const b of otherBoards) {
      const res = await this.deleteBoard(b.groupId, b._id);
      if (res) keysToDelete.push(...res.keysToDelete);
    }

    // 3. Delete remaining likes by user
    for (const [likeId, like] of [...this.likes.entries()]) {
      if (like.userId !== userId) continue;
      this.likes.delete(likeId);
      const board = this.boards.get(like.sharedBoardId);
      if (board && board.likeCount > 0) board.likeCount -= 1;
    }

    // 4. Delete remaining memberships
    for (const [memberId, member] of [...this.members.entries()]) {
      if (member.userId !== userId) continue;
      this.members.delete(memberId);
      const group = this.groups.get(member.groupId);
      if (group && group.memberCount > 0) group.memberCount -= 1;
    }

    // 5. Delete user profile
    this.users.delete(userId);
    return { keysToDelete };
  }

  async listGroupsForUser(userId: string): Promise<GroupWithRole[]> {
    const result: GroupWithRole[] = [];
    for (const m of this.members.values()) {
      if (m.userId !== userId) continue;
      const g = this.groups.get(m.groupId);
      if (g) result.push({ group: { ...g }, role: m.role });
    }
    result.sort((a, b) => b.group.updatedAt - a.group.updatedAt);
    return result;
  }

  async countGroupsOwnedByUser(userId: string): Promise<number> {
    let count = 0;
    for (const g of this.groups.values()) {
      if (g.ownerId === userId) count++;
    }
    return count;
  }

  async createGroup(
    group: GroupDoc,
    ownerMember: GroupMemberDoc,
    maxGroupsPerUser: number,
  ): Promise<GroupDoc> {
    const owned = await this.countGroupsOwnedByUser(group.ownerId);
    if (owned >= maxGroupsPerUser) {
      throw new HttpError(
        409,
        "quota_exceeded",
        `You can own at most ${maxGroupsPerUser} groups`,
      );
    }
    this.groups.set(group._id, { ...group });
    this.members.set(ownerMember._id, { ...ownerMember });
    return { ...group };
  }

  async getGroup(groupId: string): Promise<GroupDoc | null> {
    const g = this.groups.get(groupId);
    return g ? { ...g } : null;
  }

  async renameGroup(groupId: string, name: string, now: number): Promise<GroupDoc | null> {
    const g = this.groups.get(groupId);
    if (!g) return null;
    g.name = name;
    g.updatedAt = now;
    return { ...g };
  }

  async deleteGroup(groupId: string): Promise<DeleteGroupResult> {
    const groupBoards = [...this.boards.values()].filter((b) => b.groupId === groupId);
    for (const b of groupBoards) {
      this.decrementUserStorage(b.ownerId, b.sizeBytes);
      this.boards.delete(b._id);
    }
    for (const [id, like] of [...this.likes.entries()]) {
      if (like.groupId === groupId) this.likes.delete(id);
    }
    for (const [code, inv] of [...this.invites.entries()]) {
      if (inv.groupId === groupId) this.invites.delete(code);
    }
    for (const [id, m] of [...this.members.entries()]) {
      if (m.groupId === groupId) this.members.delete(id);
    }
    this.groups.delete(groupId);
    const keysToDelete = this.releaseBoardsAssetsAndFiles(groupBoards);
    return { keysToDelete };
  }

  async getMembership(groupId: string, userId: string): Promise<GroupMemberDoc | null> {
    const m = this.members.get(makeMemberId(groupId, userId));
    return m ? { ...m } : null;
  }

  async listMembers(groupId: string): Promise<MemberWithProfile[]> {
    const groupMembers = [...this.members.values()]
      .filter((m) => m.groupId === groupId)
      .sort((a, b) => a.joinedAt - b.joinedAt);
    return groupMembers.map((m) => {
      const user = this.users.get(m.userId);
      return {
        userId: m.userId,
        displayName: user?.displayName ?? "Deleted User",
        avatarUrl: user?.avatarUrl ?? "",
        role: m.role,
        joinedAt: m.joinedAt,
      };
    });
  }

  async setMemberRole(
    groupId: string,
    userId: string,
    role: "admin" | "member",
  ): Promise<GroupMemberDoc | null> {
    const m = this.members.get(makeMemberId(groupId, userId));
    if (!m || m.role === "owner") return null;
    m.role = role;
    return { ...m };
  }

  async removeMemberAndLikes(groupId: string, userId: string): Promise<boolean> {
    const key = makeMemberId(groupId, userId);
    if (!this.members.delete(key)) return false;

    const group = this.groups.get(groupId);
    if (group && group.memberCount > 0) group.memberCount -= 1;

    for (const [likeId, like] of [...this.likes.entries()]) {
      if (like.groupId === groupId && like.userId === userId) {
        this.likes.delete(likeId);
        const board = this.boards.get(like.sharedBoardId);
        if (board && board.likeCount > 0) board.likeCount -= 1;
      }
    }
    return true;
  }

  async listInvites(groupId: string, now: number): Promise<InviteDoc[]> {
    return [...this.invites.values()]
      .filter((inv) => inv.groupId === groupId && !inv.revoked && inv.expiresAt > now)
      .sort((a, b) => b.createdAt - a.createdAt)
      .map((inv) => ({ ...inv }));
  }

  async createInvite(invite: InviteDoc): Promise<InviteDoc> {
    if (this.invites.has(invite._id)) {
      const err = new Error("duplicate key") as Error & { code: number };
      err.code = 11000;
      throw err;
    }
    this.invites.set(invite._id, { ...invite });
    return { ...invite };
  }

  async revokeInvite(groupId: string, code: string): Promise<InviteDoc | null> {
    const inv = this.invites.get(code);
    if (!inv || inv.groupId !== groupId) return null;
    inv.revoked = true;
    return { ...inv };
  }

  async joinByInvite(
    code: string,
    userId: string,
    maxMembersPerGroup: number,
    now: number,
  ): Promise<JoinInviteResult> {
    const inv = this.invites.get(code);
    if (!inv) return { status: "not_found" };
    if (inv.revoked) return { status: "revoked" };
    if (inv.expiresAt <= now) return { status: "expired" };
    if (inv.maxUses > 0 && inv.usedCount >= inv.maxUses) {
      return { status: "max_uses_reached" };
    }

    const group = this.groups.get(inv.groupId);
    if (!group) return { status: "not_found" };

    const memberKey = makeMemberId(inv.groupId, userId);
    const existing = this.members.get(memberKey);
    if (existing) {
      return { status: "already_member", group: { ...group }, role: existing.role };
    }

    if (group.memberCount >= maxMembersPerGroup) {
      return { status: "group_full" };
    }

    inv.usedCount += 1;
    group.memberCount += 1;
    group.updatedAt = now;
    const role: GroupRole = "member";
    this.members.set(memberKey, {
      _id: memberKey,
      groupId: inv.groupId,
      userId,
      role,
      joinedAt: now,
    });
    return { status: "joined", group: { ...group }, role };
  }

  async getAssetRefs(hashes: string[]): Promise<Map<string, AssetRefDoc>> {
    const map = new Map<string, AssetRefDoc>();
    for (const h of hashes) {
      const ref = this.assetRefs.get(h);
      if (ref) map.set(h, { ...ref });
    }
    return map;
  }

  async ensureUnverifiedAssetRef(asset: AssetMetaInput, now: number): Promise<AssetRefDoc> {
    const existing = this.assetRefs.get(asset.hash);
    if (existing) {
      if (existing.verified && existing.size !== asset.size) {
        throw new HttpError(
          400,
          "invalid_data",
          `Asset hash ${asset.hash} size mismatch against existing verified asset`,
        );
      }
      return { ...existing };
    }
    const doc: AssetRefDoc = {
      _id: asset.hash,
      objectKey: `assets/${asset.hash}`,
      mime: asset.mime,
      size: asset.size,
      refCount: 0,
      verified: false,
      createdAt: now,
    };
    this.assetRefs.set(asset.hash, doc);
    return { ...doc };
  }

  async getBoard(groupId: string, boardId: string): Promise<SharedBoardDoc | null> {
    const b = this.boards.get(boardId);
    if (!b || b.groupId !== groupId) return null;
    return { ...b, assetHashes: [...b.assetHashes] };
  }

  async listBoards(
    groupId: string,
    callerUserId: string,
    sort: BoardSort,
    searchQuery: string,
  ): Promise<BoardListItem[]> {
    const q = searchQuery.trim().toLowerCase();
    const list = [...this.boards.values()].filter(
      (b) => b.groupId === groupId && (q.length === 0 || b.title.toLowerCase().includes(q)),
    );

    list.sort((a, b) => {
      if (sort === "likes") {
        if (b.likeCount !== a.likeCount) return b.likeCount - a.likeCount;
        if (b.updatedAt !== a.updatedAt) return b.updatedAt - a.updatedAt;
        return b._id.localeCompare(a._id);
      }
      if (sort === "name") {
        const cmp = a.title.localeCompare(b.title, "en", { sensitivity: "base" });
        if (cmp !== 0) return cmp;
        if (b.updatedAt !== a.updatedAt) return b.updatedAt - a.updatedAt;
        return b._id.localeCompare(a._id);
      }
      if (b.updatedAt !== a.updatedAt) return b.updatedAt - a.updatedAt;
      return b._id.localeCompare(a._id);
    });

    return list.map((board) => {
      const owner = this.users.get(board.ownerId);
      return {
        board: { ...board, assetHashes: [...board.assetHashes] },
        ownerName: owner?.displayName ?? "Deleted User",
        ownerAvatarUrl: owner?.avatarUrl ?? "",
        likedByMe: this.likes.has(makeLikeId(board._id, callerUserId)),
      };
    });
  }

  async commitBoard(input: CommitBoardInput): Promise<CommitBoardResult> {
    const existing = this.boards.get(input.sharedBoardId);
    const newHashes = input.assets.map((a) => a.hash);
    const newHashSet = new Set(newHashes);
    const keysToDelete: string[] = [];

    if (!existing) {
      if (input.version !== 1) {
        throw new HttpError(409, "conflict", "New shared boards must start at version 1");
      }
      const user = this.users.get(input.ownerId);
      if (!user) throw new HttpError(404, "not_found", "User not found");
      if (user.storageUsedBytes + input.sizeBytes > input.maxUserStorageBytes) {
        throw new HttpError(413, "quota_exceeded", "User storage quota exceeded");
      }
      const group = this.groups.get(input.groupId);
      if (!group) throw new HttpError(404, "not_found", "Group not found");
      if (group.boardCount >= input.maxBoardsPerGroup) {
        throw new HttpError(
          409,
          "quota_exceeded",
          `Group has reached the maximum of ${input.maxBoardsPerGroup} shared boards`,
        );
      }

      const board: SharedBoardDoc = {
        _id: input.sharedBoardId,
        groupId: input.groupId,
        ownerId: input.ownerId,
        sourceBoardId: input.sourceBoardId,
        title: input.title,
        version: 1,
        manifestKey: input.manifestKey,
        manifestSize: input.manifestSize,
        thumbnailKey: input.thumbnailKey,
        thumbnailSize: input.thumbnailSize,
        assetHashes: [...newHashes],
        sizeBytes: input.sizeBytes,
        assetBytesTotal: input.assetBytesTotal,
        likeCount: 0,
        createdAt: input.now,
        updatedAt: input.now,
      };
      this.boards.set(board._id, board);
      group.boardCount += 1;
      group.updatedAt = input.now;
      user.storageUsedBytes += input.sizeBytes;
      user.updatedAt = input.now;

      for (const asset of input.assets) {
        const ref = this.assetRefs.get(asset.hash);
        if (ref) {
          ref.verified = true;
          ref.mime = asset.mime;
          ref.size = asset.size;
          ref.refCount += 1;
        } else {
          this.assetRefs.set(asset.hash, {
            _id: asset.hash,
            objectKey: `assets/${asset.hash}`,
            mime: asset.mime,
            size: asset.size,
            refCount: 1,
            verified: true,
            createdAt: input.now,
          });
        }
      }
      return {
        board: { ...board, assetHashes: [...board.assetHashes] },
        created: true,
        keysToDelete,
      };
    }

    if (existing.groupId !== input.groupId) {
      throw new HttpError(404, "not_found", "Shared board not found in this group");
    }
    if (existing.ownerId !== input.ownerId) {
      throw new HttpError(403, "forbidden", "Only the board owner can update this shared board");
    }
    if (input.version !== existing.version + 1) {
      throw new HttpError(
        409,
        "conflict",
        `Version conflict: expected ${existing.version + 1}, got ${input.version}`,
      );
    }

    const storageDelta = input.sizeBytes - existing.sizeBytes;
    const user = this.users.get(input.ownerId);
    if (!user) throw new HttpError(404, "not_found", "User not found");
    if (storageDelta > 0 && user.storageUsedBytes + storageDelta > input.maxUserStorageBytes) {
      throw new HttpError(413, "quota_exceeded", "User storage quota exceeded");
    }

    const oldHashes = [...existing.assetHashes];
    const oldHashSet = new Set(oldHashes);
    if (existing.manifestKey !== input.manifestKey) keysToDelete.push(existing.manifestKey);
    if (existing.thumbnailKey && existing.thumbnailKey !== input.thumbnailKey) {
      keysToDelete.push(existing.thumbnailKey);
    }

    existing.sourceBoardId = input.sourceBoardId;
    existing.title = input.title;
    existing.version = input.version;
    existing.manifestKey = input.manifestKey;
    existing.manifestSize = input.manifestSize;
    existing.thumbnailKey = input.thumbnailKey;
    existing.thumbnailSize = input.thumbnailSize;
    existing.assetHashes = [...newHashes];
    existing.sizeBytes = input.sizeBytes;
    existing.assetBytesTotal = input.assetBytesTotal;
    existing.updatedAt = input.now;

    const group = this.groups.get(input.groupId);
    if (group) group.updatedAt = input.now;

    user.storageUsedBytes = Math.max(0, user.storageUsedBytes + storageDelta);
    user.updatedAt = input.now;

    for (const asset of input.assets) {
      if (!oldHashSet.has(asset.hash)) {
        const ref = this.assetRefs.get(asset.hash);
        if (ref) {
          ref.verified = true;
          ref.mime = asset.mime;
          ref.size = asset.size;
          ref.refCount += 1;
        } else {
          this.assetRefs.set(asset.hash, {
            _id: asset.hash,
            objectKey: `assets/${asset.hash}`,
            mime: asset.mime,
            size: asset.size,
            refCount: 1,
            verified: true,
            createdAt: input.now,
          });
        }
      }
    }

    for (const oldHash of oldHashes) {
      if (!newHashSet.has(oldHash)) {
        const ref = this.assetRefs.get(oldHash);
        if (!ref) continue;
        ref.refCount -= 1;
        if (ref.refCount <= 0) {
          this.assetRefs.delete(oldHash);
          keysToDelete.push(ref.objectKey);
        }
      }
    }

    return {
      board: { ...existing, assetHashes: [...existing.assetHashes] },
      created: false,
      keysToDelete,
    };
  }

  async deleteBoard(groupId: string, boardId: string): Promise<DeleteBoardResult | null> {
    const board = this.boards.get(boardId);
    if (!board || board.groupId !== groupId) return null;

    this.boards.delete(boardId);
    for (const [id, like] of [...this.likes.entries()]) {
      if (like.sharedBoardId === boardId) this.likes.delete(id);
    }
    const group = this.groups.get(groupId);
    if (group && group.boardCount > 0) group.boardCount -= 1;
    this.decrementUserStorage(board.ownerId, board.sizeBytes);
    const keysToDelete = this.releaseBoardsAssetsAndFiles([board]);
    return { keysToDelete };
  }

  async hasUserLikedBoard(boardId: string, userId: string): Promise<boolean> {
    return this.likes.has(makeLikeId(boardId, userId));
  }

  async likeBoard(
    groupId: string,
    boardId: string,
    userId: string,
    now: number,
  ): Promise<{ liked: true; likeCount: number } | null> {
    const board = this.boards.get(boardId);
    if (!board || board.groupId !== groupId) return null;
    const id = makeLikeId(boardId, userId);
    if (!this.likes.has(id)) {
      this.likes.set(id, { _id: id, groupId, sharedBoardId: boardId, userId, createdAt: now });
      board.likeCount += 1;
    }
    return { liked: true, likeCount: board.likeCount };
  }

  async unlikeBoard(
    groupId: string,
    boardId: string,
    userId: string,
  ): Promise<{ liked: false; likeCount: number } | null> {
    const board = this.boards.get(boardId);
    if (!board || board.groupId !== groupId) return null;
    const id = makeLikeId(boardId, userId);
    if (this.likes.delete(id) && board.likeCount > 0) {
      board.likeCount -= 1;
    }
    return { liked: false, likeCount: board.likeCount };
  }

  async listLikers(
    groupId: string,
    boardId: string,
    limit: number,
    cursor: LikeCursor | null,
  ): Promise<{ items: LikeListItem[]; nextCursor: LikeCursor | null }> {
    const all = [...this.likes.values()]
      .filter((l) => l.groupId === groupId && l.sharedBoardId === boardId)
      .filter(
        (l) =>
          !cursor ||
          l.createdAt < cursor.createdAt ||
          (l.createdAt === cursor.createdAt && l._id < cursor.id),
      )
      .sort((a, b) => {
        if (b.createdAt !== a.createdAt) return b.createdAt - a.createdAt;
        return b._id.localeCompare(a._id);
      });

    const hasMore = all.length > limit;
    const page = hasMore ? all.slice(0, limit) : all;
    const items: LikeListItem[] = page.map((l) => {
      const user = this.users.get(l.userId);
      return {
        userId: l.userId,
        displayName: user?.displayName ?? "Deleted User",
        avatarUrl: user?.avatarUrl ?? "",
        likedAt: l.createdAt,
        id: l._id,
      };
    });
    const last = page[page.length - 1];
    return {
      items,
      nextCursor: hasMore && last ? { createdAt: last.createdAt, id: last._id } : null,
    };
  }
}

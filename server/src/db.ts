import { MongoClient, type Collection, type Db } from "mongodb";
import { DEFAULT_DISPLAY_NAME, type AuthClaims } from "./auth";
import { HttpError, type Env } from "./env";

export type GroupRole = "owner" | "admin" | "member";
export type BoardSort = "updated" | "likes" | "name";

export interface UserDoc {
  _id: string;
  displayName: string;
  avatarUrl: string;
  email: string;
  storageUsedBytes: number;
  createdAt: number;
  updatedAt: number;
}

export interface GroupDoc {
  _id: string;
  name: string;
  ownerId: string;
  memberCount: number;
  boardCount: number;
  createdAt: number;
  updatedAt: number;
}

export interface GroupMemberDoc {
  _id: string;
  groupId: string;
  userId: string;
  role: GroupRole;
  joinedAt: number;
}

export interface InviteDoc {
  _id: string; // XXXX-XXXX
  groupId: string;
  createdBy: string;
  expiresAt: number;
  maxUses: number; // 0 = unlimited
  usedCount: number;
  revoked: boolean;
  createdAt: number;
}

export interface SharedBoardDoc {
  _id: string;
  groupId: string;
  ownerId: string;
  sourceBoardId: string;
  title: string;
  version: number;
  manifestKey: string;
  manifestSize: number;
  thumbnailKey: string | null;
  thumbnailSize: number;
  assetHashes: string[];
  sizeBytes: number; // manifestSize + thumbnailSize + assetBytesTotal
  assetBytesTotal: number;
  likeCount: number;
  createdAt: number;
  updatedAt: number;
}

export interface BoardLikeDoc {
  _id: string; // `${sharedBoardId}_${userId}`
  groupId: string;
  sharedBoardId: string;
  userId: string;
  createdAt: number;
}

export interface AssetRefDoc {
  _id: string; // lowercase sha256 hex
  objectKey: string; // `assets/${hash}`
  mime: string;
  size: number;
  refCount: number;
  verified: boolean;
  createdAt: number;
}

export interface GroupWithRole {
  group: GroupDoc;
  role: GroupRole;
}

export interface MemberWithProfile {
  userId: string;
  displayName: string;
  avatarUrl: string;
  role: GroupRole;
  joinedAt: number;
}

export interface BoardListItem {
  board: SharedBoardDoc;
  ownerName: string;
  ownerAvatarUrl: string;
  likedByMe: boolean;
}

export interface LikeListItem {
  userId: string;
  displayName: string;
  avatarUrl: string;
  likedAt: number;
  id: string;
}

export interface LikeCursor {
  createdAt: number;
  id: string;
}

export interface AssetMetaInput {
  hash: string;
  mime: string;
  size: number;
}

export interface CommitBoardInput {
  sharedBoardId: string;
  groupId: string;
  ownerId: string;
  sourceBoardId: string;
  title: string;
  version: number;
  manifestKey: string;
  manifestSize: number;
  thumbnailKey: string | null;
  thumbnailSize: number;
  assets: AssetMetaInput[];
  assetBytesTotal: number;
  sizeBytes: number;
  maxBoardsPerGroup: number;
  maxUserStorageBytes: number;
  now: number;
}

export interface CommitBoardResult {
  board: SharedBoardDoc;
  created: boolean;
  keysToDelete: string[];
}

export interface DeleteAccountResult {
  keysToDelete: string[];
}

export interface DeleteGroupResult {
  keysToDelete: string[];
}

export interface DeleteBoardResult {
  keysToDelete: string[];
}

export type JoinInviteResult =
  | { status: "joined"; group: GroupDoc; role: GroupRole }
  | { status: "already_member"; group: GroupDoc; role: GroupRole }
  | { status: "not_found" }
  | { status: "revoked" }
  | { status: "expired" }
  | { status: "max_uses_reached" }
  | { status: "group_full" };

export interface CloudRepo {
  // Users
  upsertUserFromClaims(claims: AuthClaims, now: number): Promise<UserDoc>;
  getUser(userId: string): Promise<UserDoc | null>;
  getUsersByIds(userIds: string[]): Promise<Map<string, UserDoc>>;
  updateUserDisplayName(userId: string, displayName: string, now: number): Promise<UserDoc | null>;
  deleteAccount(userId: string): Promise<DeleteAccountResult>;

  // Groups & Members
  listGroupsForUser(userId: string): Promise<GroupWithRole[]>;
  countGroupsOwnedByUser(userId: string): Promise<number>;
  createGroup(
    group: GroupDoc,
    ownerMember: GroupMemberDoc,
    maxGroupsPerUser: number,
  ): Promise<GroupDoc>;
  getGroup(groupId: string): Promise<GroupDoc | null>;
  renameGroup(groupId: string, name: string, now: number): Promise<GroupDoc | null>;
  deleteGroup(groupId: string): Promise<DeleteGroupResult>;
  getMembership(groupId: string, userId: string): Promise<GroupMemberDoc | null>;
  listMembers(groupId: string): Promise<MemberWithProfile[]>;
  setMemberRole(groupId: string, userId: string, role: "admin" | "member"): Promise<GroupMemberDoc | null>;
  removeMemberAndLikes(groupId: string, userId: string): Promise<boolean>;

  // Invites
  listInvites(groupId: string, now: number): Promise<InviteDoc[]>;
  createInvite(invite: InviteDoc): Promise<InviteDoc>;
  revokeInvite(groupId: string, code: string): Promise<InviteDoc | null>;
  joinByInvite(
    code: string,
    userId: string,
    maxMembersPerGroup: number,
    now: number,
  ): Promise<JoinInviteResult>;

  // Assets & Boards
  getAssetRefs(hashes: string[]): Promise<Map<string, AssetRefDoc>>;
  ensureUnverifiedAssetRef(asset: AssetMetaInput, now: number): Promise<AssetRefDoc>;
  getBoard(groupId: string, boardId: string): Promise<SharedBoardDoc | null>;
  listBoards(
    groupId: string,
    callerUserId: string,
    sort: BoardSort,
    searchQuery: string,
  ): Promise<BoardListItem[]>;
  commitBoard(input: CommitBoardInput): Promise<CommitBoardResult>;
  deleteBoard(groupId: string, boardId: string): Promise<DeleteBoardResult | null>;

  // Likes
  hasUserLikedBoard(boardId: string, userId: string): Promise<boolean>;
  likeBoard(
    groupId: string,
    boardId: string,
    userId: string,
    now: number,
  ): Promise<{ liked: true; likeCount: number } | null>;
  unlikeBoard(
    groupId: string,
    boardId: string,
    userId: string,
  ): Promise<{ liked: false; likeCount: number } | null>;
  listLikers(
    groupId: string,
    boardId: string,
    limit: number,
    cursor: LikeCursor | null,
  ): Promise<{ items: LikeListItem[]; nextCursor: LikeCursor | null }>;
}

export function isDuplicateKeyError(err: unknown): boolean {
  return (
    typeof err === "object" &&
    err !== null &&
    "code" in err &&
    (err as { code?: unknown }).code === 11000
  );
}

export function escapeRegex(input: string): string {
  return input.replace(/[.*+?^${}()|[\]\\]/g, "\\$&");
}

function makeMemberId(groupId: string, userId: string): string {
  return `${groupId}_${userId}`;
}

function makeLikeId(boardId: string, userId: string): string {
  return `${boardId}_${userId}`;
}

export interface MongoConnection {
  client: MongoClient;
  db: Db;
}

export async function connectMongo(env: Env): Promise<MongoConnection> {
  const uri = env.MONGODB_URI?.trim();
  const dbName = env.MONGODB_DB?.trim() || "whiteboard";
  if (!uri) {
    throw new HttpError(500, "server_error", "MONGODB_URI is not configured");
  }
  const client = new MongoClient(uri, {
    maxPoolSize: 2,
    minPoolSize: 0,
    serverSelectionTimeoutMS: 8000,
  });
  try {
    await client.connect();
  } catch (err) {
    await client.close().catch(() => {});
    throw err;
  }
  return { client, db: client.db(dbName) };
}

export class MongoRepo implements CloudRepo {
  private readonly users: Collection<UserDoc>;
  private readonly groups: Collection<GroupDoc>;
  private readonly groupMembers: Collection<GroupMemberDoc>;
  private readonly invites: Collection<InviteDoc>;
  private readonly sharedBoards: Collection<SharedBoardDoc>;
  private readonly boardLikes: Collection<BoardLikeDoc>;
  private readonly assetsRef: Collection<AssetRefDoc>;

  constructor(db: Db) {
    this.users = db.collection<UserDoc>("users");
    this.groups = db.collection<GroupDoc>("groups");
    this.groupMembers = db.collection<GroupMemberDoc>("group_members");
    this.invites = db.collection<InviteDoc>("invites");
    this.sharedBoards = db.collection<SharedBoardDoc>("shared_boards");
    this.boardLikes = db.collection<BoardLikeDoc>("board_likes");
    this.assetsRef = db.collection<AssetRefDoc>("assets_ref");
  }

  async upsertUserFromClaims(claims: AuthClaims, now: number): Promise<UserDoc> {
    const setOnInsert: Record<string, unknown> = {
      displayName: claims.displayName,
      storageUsedBytes: 0,
      createdAt: now,
    };
    const setFields: Record<string, unknown> = {
      updatedAt: now,
    };
    if (claims.email) {
      setFields.email = claims.email;
    } else {
      setOnInsert.email = "";
    }
    if (claims.avatarUrl) {
      setFields.avatarUrl = claims.avatarUrl;
    } else {
      setOnInsert.avatarUrl = "";
    }
    const result = await this.users.findOneAndUpdate(
      { _id: claims.userId },
      {
        $setOnInsert: setOnInsert,
        $set: setFields,
      },
      { upsert: true, returnDocument: "after" },
    );
    if (!result) {
      throw new HttpError(500, "server_error", "Failed to upsert user");
    }
    if (
      result.displayName === DEFAULT_DISPLAY_NAME &&
      claims.displayName !== DEFAULT_DISPLAY_NAME
    ) {
      const upgraded = await this.updateUserDisplayName(
        claims.userId,
        claims.displayName,
        now,
      );
      if (upgraded) return upgraded;
    }
    return result;
  }

  async getUser(userId: string): Promise<UserDoc | null> {
    return this.users.findOne({ _id: userId });
  }

  async getUsersByIds(userIds: string[]): Promise<Map<string, UserDoc>> {
    const unique = [...new Set(userIds)];
    const map = new Map<string, UserDoc>();
    if (unique.length === 0) return map;
    const docs = await this.users.find({ _id: { $in: unique } }).toArray();
    for (const doc of docs) map.set(doc._id, doc);
    return map;
  }

  async updateUserDisplayName(
    userId: string,
    displayName: string,
    now: number,
  ): Promise<UserDoc | null> {
    return this.users.findOneAndUpdate(
      { _id: userId },
      { $set: { displayName, updatedAt: now } },
      { returnDocument: "after" },
    );
  }

  private async releaseBoardsAssetsAndFiles(
    boards: SharedBoardDoc[],
  ): Promise<string[]> {
    const keysToDelete: string[] = [];
    const assetDecrements = new Map<string, number>();

    for (const board of boards) {
      keysToDelete.push(board.manifestKey);
      if (board.thumbnailKey) keysToDelete.push(board.thumbnailKey);
      for (const hash of board.assetHashes) {
        assetDecrements.set(hash, (assetDecrements.get(hash) ?? 0) + 1);
      }
    }

    for (const [hash, count] of assetDecrements) {
      const updated = await this.assetsRef.findOneAndUpdate(
        { _id: hash },
        { $inc: { refCount: -count } },
        { returnDocument: "after" },
      );
      if (updated && updated.refCount <= 0) {
        await this.assetsRef.deleteOne({ _id: hash, refCount: { $lte: 0 } });
        keysToDelete.push(updated.objectKey);
      }
    }

    return keysToDelete;
  }

  private async decrementUserStorage(userId: string, bytes: number): Promise<void> {
    if (bytes <= 0) return;
    const user = await this.users.findOne({ _id: userId });
    if (!user) return;
    const next = Math.max(0, user.storageUsedBytes - bytes);
    await this.users.updateOne({ _id: userId }, { $set: { storageUsedBytes: next } });
  }

  async deleteAccount(userId: string): Promise<DeleteAccountResult> {
    const keysToDelete: string[] = [];

    // 1. Delete all groups owned by this user (and everything inside them)
    const ownedGroups = await this.groups.find({ ownerId: userId }).toArray();
    const ownedGroupIds = new Set(ownedGroups.map((g) => g._id));
    for (const group of ownedGroups) {
      const res = await this.deleteGroup(group._id);
      keysToDelete.push(...res.keysToDelete);
    }

    // 2. Delete all remaining shared boards owned by this user in other groups
    const otherBoards = await this.sharedBoards
      .find({ ownerId: userId, groupId: { $nin: [...ownedGroupIds] } })
      .toArray();
    if (otherBoards.length > 0) {
      const otherBoardIds = otherBoards.map((b) => b._id);
      await this.boardLikes.deleteMany({ sharedBoardId: { $in: otherBoardIds } });
      await this.sharedBoards.deleteMany({ _id: { $in: otherBoardIds } });
      const groupBoardDeltas = new Map<string, number>();
      for (const board of otherBoards) {
        groupBoardDeltas.set(board.groupId, (groupBoardDeltas.get(board.groupId) ?? 0) + 1);
      }
      for (const [gid, count] of groupBoardDeltas) {
        await this.groups.updateOne({ _id: gid }, { $inc: { boardCount: -count } });
      }
      keysToDelete.push(...(await this.releaseBoardsAssetsAndFiles(otherBoards)));
    }

    // 3. Delete user's remaining likes and decrement likeCount on affected boards
    const userLikes = await this.boardLikes.find({ userId }).toArray();
    if (userLikes.length > 0) {
      await this.boardLikes.deleteMany({ userId });
      for (const like of userLikes) {
        await this.sharedBoards.updateOne(
          { _id: like.sharedBoardId, likeCount: { $gt: 0 } },
          { $inc: { likeCount: -1 } },
        );
      }
    }

    // 4. Delete user's remaining memberships and decrement memberCount on those groups
    const memberships = await this.groupMembers.find({ userId }).toArray();
    if (memberships.length > 0) {
      await this.groupMembers.deleteMany({ userId });
      for (const membership of memberships) {
        await this.groups.updateOne(
          { _id: membership.groupId, memberCount: { $gt: 0 } },
          { $inc: { memberCount: -1 } },
        );
      }
    }

    // 5. Delete the user document
    await this.users.deleteOne({ _id: userId });

    return { keysToDelete };
  }

  async listGroupsForUser(userId: string): Promise<GroupWithRole[]> {
    const memberships = await this.groupMembers
      .find({ userId })
      .sort({ joinedAt: -1 })
      .toArray();
    if (memberships.length === 0) return [];
    const roleByGroup = new Map<string, GroupRole>();
    for (const m of memberships) roleByGroup.set(m.groupId, m.role);
    const groups = await this.groups
      .find({ _id: { $in: [...roleByGroup.keys()] } })
      .sort({ updatedAt: -1 })
      .toArray();
    return groups.map((group) => ({
      group,
      role: roleByGroup.get(group._id) ?? "member",
    }));
  }

  async countGroupsOwnedByUser(userId: string): Promise<number> {
    return this.groups.countDocuments({ ownerId: userId });
  }

  async createGroup(
    group: GroupDoc,
    ownerMember: GroupMemberDoc,
    maxGroupsPerUser: number,
  ): Promise<GroupDoc> {
    const ownedCount = await this.groups.countDocuments({ ownerId: group.ownerId });
    if (ownedCount >= maxGroupsPerUser) {
      throw new HttpError(
        409,
        "quota_exceeded",
        `You can own at most ${maxGroupsPerUser} groups`,
      );
    }
    await this.groups.insertOne(group);
    try {
      await this.groupMembers.insertOne(ownerMember);
    } catch (err) {
      await this.groups.deleteOne({ _id: group._id });
      throw err;
    }
    return group;
  }

  async getGroup(groupId: string): Promise<GroupDoc | null> {
    return this.groups.findOne({ _id: groupId });
  }

  async renameGroup(groupId: string, name: string, now: number): Promise<GroupDoc | null> {
    return this.groups.findOneAndUpdate(
      { _id: groupId },
      { $set: { name, updatedAt: now } },
      { returnDocument: "after" },
    );
  }

  async deleteGroup(groupId: string): Promise<DeleteGroupResult> {
    const boards = await this.sharedBoards.find({ groupId }).toArray();
    const storageByOwner = new Map<string, number>();
    for (const board of boards) {
      storageByOwner.set(
        board.ownerId,
        (storageByOwner.get(board.ownerId) ?? 0) + board.sizeBytes,
      );
    }

    await this.boardLikes.deleteMany({ groupId });
    await this.sharedBoards.deleteMany({ groupId });
    await this.invites.deleteMany({ groupId });
    await this.groupMembers.deleteMany({ groupId });
    await this.groups.deleteOne({ _id: groupId });

    for (const [ownerId, bytes] of storageByOwner) {
      await this.decrementUserStorage(ownerId, bytes);
    }

    const keysToDelete = await this.releaseBoardsAssetsAndFiles(boards);
    return { keysToDelete };
  }

  async getMembership(groupId: string, userId: string): Promise<GroupMemberDoc | null> {
    return this.groupMembers.findOne({ groupId, userId });
  }

  async listMembers(groupId: string): Promise<MemberWithProfile[]> {
    const memberships = await this.groupMembers
      .find({ groupId })
      .sort({ joinedAt: 1 })
      .toArray();
    const users = await this.getUsersByIds(memberships.map((m) => m.userId));
    return memberships.map((m) => {
      const user = users.get(m.userId);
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
    return this.groupMembers.findOneAndUpdate(
      { groupId, userId, role: { $ne: "owner" } },
      { $set: { role } },
      { returnDocument: "after" },
    );
  }

  async removeMemberAndLikes(groupId: string, userId: string): Promise<boolean> {
    const deleted = await this.groupMembers.deleteOne({ groupId, userId });
    if (deleted.deletedCount === 0) return false;

    await this.groups.updateOne(
      { _id: groupId, memberCount: { $gt: 0 } },
      { $inc: { memberCount: -1 } },
    );

    const likes = await this.boardLikes.find({ groupId, userId }).toArray();
    if (likes.length > 0) {
      await this.boardLikes.deleteMany({ groupId, userId });
      for (const like of likes) {
        await this.sharedBoards.updateOne(
          { _id: like.sharedBoardId, likeCount: { $gt: 0 } },
          { $inc: { likeCount: -1 } },
        );
      }
    }
    return true;
  }

  async listInvites(groupId: string, now: number): Promise<InviteDoc[]> {
    return this.invites
      .find({
        groupId,
        revoked: false,
        expiresAt: { $gt: now },
      })
      .sort({ createdAt: -1 })
      .toArray();
  }

  async createInvite(invite: InviteDoc): Promise<InviteDoc> {
    await this.invites.insertOne(invite);
    return invite;
  }

  async revokeInvite(groupId: string, code: string): Promise<InviteDoc | null> {
    return this.invites.findOneAndUpdate(
      { _id: code, groupId },
      { $set: { revoked: true } },
      { returnDocument: "after" },
    );
  }

  async joinByInvite(
    code: string,
    userId: string,
    maxMembersPerGroup: number,
    now: number,
  ): Promise<JoinInviteResult> {
    const invite = await this.invites.findOne({ _id: code });
    if (!invite) return { status: "not_found" };
    if (invite.revoked) return { status: "revoked" };
    if (invite.expiresAt <= now) return { status: "expired" };
    if (invite.maxUses > 0 && invite.usedCount >= invite.maxUses) {
      return { status: "max_uses_reached" };
    }

    const existingMembership = await this.groupMembers.findOne({
      groupId: invite.groupId,
      userId,
    });
    if (existingMembership) {
      const group = await this.groups.findOne({ _id: invite.groupId });
      if (!group) return { status: "not_found" };
      return { status: "already_member", group, role: existingMembership.role };
    }

    // Atomically reserve an invite use
    const claimedInvite = await this.invites.findOneAndUpdate(
      {
        _id: code,
        revoked: false,
        expiresAt: { $gt: now },
        $or: [
          { maxUses: 0 },
          { $expr: { $lt: ["$usedCount", "$maxUses"] } },
        ],
      },
      { $inc: { usedCount: 1 } },
      { returnDocument: "after" },
    );
    if (!claimedInvite) {
      const fresh = await this.invites.findOne({ _id: code });
      if (!fresh) return { status: "not_found" };
      if (fresh.revoked) return { status: "revoked" };
      if (fresh.expiresAt <= now) return { status: "expired" };
      return { status: "max_uses_reached" };
    }

    // Atomically reserve a member slot respecting MAX_MEMBERS_PER_GROUP
    const reservedGroup = await this.groups.findOneAndUpdate(
      { _id: invite.groupId, memberCount: { $lt: maxMembersPerGroup } },
      { $inc: { memberCount: 1 }, $set: { updatedAt: now } },
      { returnDocument: "after" },
    );
    if (!reservedGroup) {
      await this.invites.updateOne({ _id: code, usedCount: { $gt: 0 } }, { $inc: { usedCount: -1 } });
      const groupExists = await this.groups.findOne({ _id: invite.groupId });
      return groupExists ? { status: "group_full" } : { status: "not_found" };
    }

    try {
      await this.groupMembers.insertOne({
        _id: makeMemberId(invite.groupId, userId),
        groupId: invite.groupId,
        userId,
        role: "member",
        joinedAt: now,
      });
    } catch (err) {
      await this.groups.updateOne({ _id: invite.groupId, memberCount: { $gt: 0 } }, { $inc: { memberCount: -1 } });
      await this.invites.updateOne({ _id: code, usedCount: { $gt: 0 } }, { $inc: { usedCount: -1 } });
      if (isDuplicateKeyError(err)) {
        const existing = await this.groupMembers.findOne({ groupId: invite.groupId, userId });
        const group = await this.groups.findOne({ _id: invite.groupId });
        if (existing && group) {
          return { status: "already_member", group, role: existing.role };
        }
      }
      throw err;
    }

    return { status: "joined", group: reservedGroup, role: "member" };
  }

  async getAssetRefs(hashes: string[]): Promise<Map<string, AssetRefDoc>> {
    const unique = [...new Set(hashes)];
    const map = new Map<string, AssetRefDoc>();
    if (unique.length === 0) return map;
    const docs = await this.assetsRef.find({ _id: { $in: unique } }).toArray();
    for (const doc of docs) map.set(doc._id, doc);
    return map;
  }

  async ensureUnverifiedAssetRef(asset: AssetMetaInput, now: number): Promise<AssetRefDoc> {
    const existing = await this.assetsRef.findOne({ _id: asset.hash });
    if (existing) {
      if (existing.verified && existing.size !== asset.size) {
        throw new HttpError(
          400,
          "invalid_data",
          `Asset hash ${asset.hash} size mismatch against existing verified asset`,
        );
      }
      return existing;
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
    try {
      await this.assetsRef.insertOne(doc);
      return doc;
    } catch (err) {
      if (isDuplicateKeyError(err)) {
        const raced = await this.assetsRef.findOne({ _id: asset.hash });
        if (raced) return raced;
      }
      throw err;
    }
  }

  async getBoard(groupId: string, boardId: string): Promise<SharedBoardDoc | null> {
    return this.sharedBoards.findOne({ _id: boardId, groupId });
  }

  async listBoards(
    groupId: string,
    callerUserId: string,
    sort: BoardSort,
    searchQuery: string,
  ): Promise<BoardListItem[]> {
    const filter: Record<string, unknown> = { groupId };
    const trimmedQuery = searchQuery.trim();
    if (trimmedQuery.length > 0) {
      filter.title = { $regex: escapeRegex(trimmedQuery), $options: "i" };
    }

    const sortSpec: Record<string, 1 | -1> =
      sort === "likes"
        ? { likeCount: -1, updatedAt: -1, _id: -1 }
        : sort === "name"
          ? { title: 1, updatedAt: -1, _id: -1 }
          : { updatedAt: -1, _id: -1 };

    const cursor = this.sharedBoards.find(filter).sort(sortSpec);
    if (sort === "name") {
      cursor.collation({ locale: "en", strength: 2 });
    }
    const boards = await cursor.toArray();
    if (boards.length === 0) return [];

    const [owners, myLikes] = await Promise.all([
      this.getUsersByIds(boards.map((b) => b.ownerId)),
      this.boardLikes
        .find({
          groupId,
          userId: callerUserId,
          sharedBoardId: { $in: boards.map((b) => b._id) },
        })
        .toArray(),
    ]);
    const likedSet = new Set(myLikes.map((l) => l.sharedBoardId));

    return boards.map((board) => {
      const owner = owners.get(board.ownerId);
      return {
        board,
        ownerName: owner?.displayName ?? "Deleted User",
        ownerAvatarUrl: owner?.avatarUrl ?? "",
        likedByMe: likedSet.has(board._id),
      };
    });
  }

  async commitBoard(input: CommitBoardInput): Promise<CommitBoardResult> {
    const existing = await this.sharedBoards.findOne({ _id: input.sharedBoardId });
    const newHashes = input.assets.map((a) => a.hash);
    const newHashSet = new Set(newHashes);
    const keysToDelete: string[] = [];

    if (!existing) {
      if (input.version !== 1) {
        throw new HttpError(409, "conflict", "New shared boards must start at version 1");
      }

      // Check user storage quota atomically
      const user = await this.users.findOne({ _id: input.ownerId });
      if (!user) throw new HttpError(404, "not_found", "User not found");
      if (user.storageUsedBytes + input.sizeBytes > input.maxUserStorageBytes) {
        throw new HttpError(413, "quota_exceeded", "User storage quota exceeded");
      }

      // Atomically reserve board slot in group
      const group = await this.groups.findOneAndUpdate(
        { _id: input.groupId, boardCount: { $lt: input.maxBoardsPerGroup } },
        { $inc: { boardCount: 1 }, $set: { updatedAt: input.now } },
        { returnDocument: "after" },
      );
      if (!group) {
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
        assetHashes: newHashes,
        sizeBytes: input.sizeBytes,
        assetBytesTotal: input.assetBytesTotal,
        likeCount: 0,
        createdAt: input.now,
        updatedAt: input.now,
      };

      try {
        await this.sharedBoards.insertOne(board);
      } catch (err) {
        await this.groups.updateOne(
          { _id: input.groupId, boardCount: { $gt: 0 } },
          { $inc: { boardCount: -1 } },
        );
        if (isDuplicateKeyError(err)) {
          throw new HttpError(409, "conflict", "Board already exists");
        }
        throw err;
      }

      for (const asset of input.assets) {
        await this.assetsRef.updateOne(
          { _id: asset.hash },
          {
            $set: { verified: true, mime: asset.mime, size: asset.size, objectKey: `assets/${asset.hash}` },
            $inc: { refCount: 1 },
            $setOnInsert: { createdAt: input.now },
          },
          { upsert: true },
        );
      }

      await this.users.updateOne(
        { _id: input.ownerId },
        { $inc: { storageUsedBytes: input.sizeBytes }, $set: { updatedAt: input.now } },
      );

      return { board, created: true, keysToDelete };
    }

    // Update existing board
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
    if (storageDelta > 0) {
      const user = await this.users.findOne({ _id: input.ownerId });
      if (!user) throw new HttpError(404, "not_found", "User not found");
      if (user.storageUsedBytes + storageDelta > input.maxUserStorageBytes) {
        throw new HttpError(413, "quota_exceeded", "User storage quota exceeded");
      }
    }

    const updatedBoard = await this.sharedBoards.findOneAndUpdate(
      { _id: input.sharedBoardId, groupId: input.groupId, ownerId: input.ownerId, version: existing.version },
      {
        $set: {
          sourceBoardId: input.sourceBoardId,
          title: input.title,
          version: input.version,
          manifestKey: input.manifestKey,
          manifestSize: input.manifestSize,
          thumbnailKey: input.thumbnailKey,
          thumbnailSize: input.thumbnailSize,
          assetHashes: newHashes,
          sizeBytes: input.sizeBytes,
          assetBytesTotal: input.assetBytesTotal,
          updatedAt: input.now,
        },
      },
      { returnDocument: "after" },
    );
    if (!updatedBoard) {
      throw new HttpError(409, "conflict", "Board was updated concurrently");
    }

    await this.groups.updateOne({ _id: input.groupId }, { $set: { updatedAt: input.now } });

    const oldHashSet = new Set(existing.assetHashes);
    for (const asset of input.assets) {
      if (!oldHashSet.has(asset.hash)) {
        await this.assetsRef.updateOne(
          { _id: asset.hash },
          {
            $set: { verified: true, mime: asset.mime, size: asset.size, objectKey: `assets/${asset.hash}` },
            $inc: { refCount: 1 },
            $setOnInsert: { createdAt: input.now },
          },
          { upsert: true },
        );
      }
    }

    for (const oldHash of existing.assetHashes) {
      if (!newHashSet.has(oldHash)) {
        const ref = await this.assetsRef.findOneAndUpdate(
          { _id: oldHash },
          { $inc: { refCount: -1 } },
          { returnDocument: "after" },
        );
        if (ref && ref.refCount <= 0) {
          await this.assetsRef.deleteOne({ _id: oldHash, refCount: { $lte: 0 } });
          keysToDelete.push(ref.objectKey);
        }
      }
    }

    if (existing.manifestKey !== input.manifestKey) {
      keysToDelete.push(existing.manifestKey);
    }
    if (existing.thumbnailKey && existing.thumbnailKey !== input.thumbnailKey) {
      keysToDelete.push(existing.thumbnailKey);
    }

    if (storageDelta > 0) {
      await this.users.updateOne(
        { _id: input.ownerId },
        { $inc: { storageUsedBytes: storageDelta }, $set: { updatedAt: input.now } },
      );
    } else if (storageDelta < 0) {
      await this.decrementUserStorage(input.ownerId, -storageDelta);
    }

    return { board: updatedBoard, created: false, keysToDelete };
  }

  async deleteBoard(groupId: string, boardId: string): Promise<DeleteBoardResult | null> {
    const board = await this.sharedBoards.findOneAndDelete({ _id: boardId, groupId });
    if (!board) return null;

    await this.boardLikes.deleteMany({ sharedBoardId: boardId });
    await this.groups.updateOne(
      { _id: groupId, boardCount: { $gt: 0 } },
      { $inc: { boardCount: -1 } },
    );
    await this.decrementUserStorage(board.ownerId, board.sizeBytes);
    const keysToDelete = await this.releaseBoardsAssetsAndFiles([board]);
    return { keysToDelete };
  }

  async hasUserLikedBoard(boardId: string, userId: string): Promise<boolean> {
    const doc = await this.boardLikes.findOne({ _id: makeLikeId(boardId, userId) });
    return doc !== null;
  }

  async likeBoard(
    groupId: string,
    boardId: string,
    userId: string,
    now: number,
  ): Promise<{ liked: true; likeCount: number } | null> {
    const board = await this.sharedBoards.findOne({ _id: boardId, groupId });
    if (!board) return null;

    let inserted = false;
    try {
      await this.boardLikes.insertOne({
        _id: makeLikeId(boardId, userId),
        groupId,
        sharedBoardId: boardId,
        userId,
        createdAt: now,
      });
      inserted = true;
    } catch (err) {
      if (!isDuplicateKeyError(err)) throw err;
    }

    if (inserted) {
      const updated = await this.sharedBoards.findOneAndUpdate(
        { _id: boardId, groupId },
        { $inc: { likeCount: 1 } },
        { returnDocument: "after" },
      );
      return { liked: true, likeCount: updated?.likeCount ?? board.likeCount + 1 };
    }

    const current = await this.sharedBoards.findOne({ _id: boardId, groupId });
    return { liked: true, likeCount: current?.likeCount ?? board.likeCount };
  }

  async unlikeBoard(
    groupId: string,
    boardId: string,
    userId: string,
  ): Promise<{ liked: false; likeCount: number } | null> {
    const board = await this.sharedBoards.findOne({ _id: boardId, groupId });
    if (!board) return null;

    const deleted = await this.boardLikes.deleteOne({
      _id: makeLikeId(boardId, userId),
      sharedBoardId: boardId,
      userId,
    });
    if (deleted.deletedCount === 1) {
      const updated = await this.sharedBoards.findOneAndUpdate(
        { _id: boardId, groupId, likeCount: { $gt: 0 } },
        { $inc: { likeCount: -1 } },
        { returnDocument: "after" },
      );
      return { liked: false, likeCount: updated?.likeCount ?? Math.max(0, board.likeCount - 1) };
    }

    const current = await this.sharedBoards.findOne({ _id: boardId, groupId });
    return { liked: false, likeCount: current?.likeCount ?? board.likeCount };
  }

  async listLikers(
    groupId: string,
    boardId: string,
    limit: number,
    cursor: LikeCursor | null,
  ): Promise<{ items: LikeListItem[]; nextCursor: LikeCursor | null }> {
    const filter: Record<string, unknown> = { groupId, sharedBoardId: boardId };
    if (cursor) {
      filter.$or = [
        { createdAt: { $lt: cursor.createdAt } },
        { createdAt: cursor.createdAt, _id: { $lt: cursor.id } },
      ];
    }

    const docs = await this.boardLikes
      .find(filter)
      .sort({ createdAt: -1, _id: -1 })
      .limit(limit + 1)
      .toArray();

    const hasMore = docs.length > limit;
    const page = hasMore ? docs.slice(0, limit) : docs;
    const users = await this.getUsersByIds(page.map((d) => d.userId));

    const items: LikeListItem[] = page.map((doc) => {
      const user = users.get(doc.userId);
      return {
        userId: doc.userId,
        displayName: user?.displayName ?? "Deleted User",
        avatarUrl: user?.avatarUrl ?? "",
        likedAt: doc.createdAt,
        id: doc._id,
      };
    });

    const last = page[page.length - 1];
    const nextCursor = hasMore && last ? { createdAt: last.createdAt, id: last._id } : null;
    return { items, nextCursor };
  }
}

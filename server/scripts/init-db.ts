import { MongoClient } from "mongodb";

const COLLECTIONS = [
  "users",
  "groups",
  "group_members",
  "invites",
  "shared_boards",
  "board_likes",
  "assets_ref",
] as const;

async function main(): Promise<void> {
  const uri = process.env.MONGODB_URI?.trim();
  const dbName = process.env.MONGODB_DB?.trim() || "whiteboard";

  if (!uri) {
    console.error("Error: MONGODB_URI environment variable is required.");
    process.exit(1);
  }

  const client = new MongoClient(uri);
  await client.connect();

  try {
    const db = client.db(dbName);
    const existing = new Set(
      (await db.listCollections({}, { nameOnly: true }).toArray()).map((c) => c.name),
    );

    for (const name of COLLECTIONS) {
      if (!existing.has(name)) {
        await db.createCollection(name);
        console.log(`Created collection: ${name}`);
      } else {
        console.log(`Collection exists: ${name}`);
      }
    }

    // users: _id is unique by default

    // groups
    await db.collection("groups").createIndex({ ownerId: 1 }, { name: "idx_groups_ownerId" });

    // group_members
    await db.collection("group_members").createIndex(
      { groupId: 1, userId: 1 },
      { unique: true, name: "uniq_group_members_group_user" },
    );
    await db.collection("group_members").createIndex(
      { userId: 1, joinedAt: -1 },
      { name: "idx_group_members_user_joined" },
    );

    // invites
    await db.collection("invites").createIndex(
      { groupId: 1, createdAt: -1 },
      { name: "idx_invites_group_created" },
    );
    await db.collection("invites").createIndex(
      { expiresAt: 1 },
      { name: "idx_invites_expiresAt" },
    );

    // shared_boards
    await db.collection("shared_boards").createIndex(
      { groupId: 1, updatedAt: -1 },
      { name: "idx_shared_boards_group_updated" },
    );
    await db.collection("shared_boards").createIndex(
      { groupId: 1, likeCount: -1, updatedAt: -1 },
      { name: "idx_shared_boards_group_likes_updated" },
    );
    await db.collection("shared_boards").createIndex(
      { groupId: 1, title: 1 },
      { name: "idx_shared_boards_group_title", collation: { locale: "en", strength: 2 } },
    );
    await db.collection("shared_boards").createIndex(
      { ownerId: 1 },
      { name: "idx_shared_boards_ownerId" },
    );

    // board_likes
    await db.collection("board_likes").createIndex(
      { sharedBoardId: 1, userId: 1 },
      { unique: true, name: "uniq_board_likes_board_user" },
    );
    await db.collection("board_likes").createIndex(
      { sharedBoardId: 1, createdAt: -1 },
      { name: "idx_board_likes_board_created" },
    );
    await db.collection("board_likes").createIndex(
      { userId: 1 },
      { name: "idx_board_likes_userId" },
    );

    // assets_ref
    await db.collection("assets_ref").createIndex(
      { verified: 1, createdAt: 1 },
      { name: "idx_assets_ref_verified_created" },
    );

    console.log(`Database '${dbName}' initialized successfully.`);
  } finally {
    await client.close();
  }
}

main().catch((err) => {
  console.error("init-db failed:", err);
  process.exit(1);
});

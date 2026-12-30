import type { Env } from "../env";

export interface ActiveRoomSummary {
  code: string;
  title: string;
  readOnly: boolean;
  createdAt: number;
  expiresAt: number;
}

interface SqlCursor {
  toArray(): Record<string, unknown>[];
}

export interface SqlLike {
  exec(query: string, ...bindings: unknown[]): SqlCursor;
}

export interface UserRoomsState {
  storage: {
    sql: SqlLike;
  };
}

/**
 * Per-user SQLite Durable Object tracking a host's active live rooms.
 * Enforces MAX_ACTIVE_ROOMS_PER_USER and powers "My Active Rooms" without MongoDB.
 */
export class UserRooms {
  private readonly sql: SqlLike;
  private readonly nowFn: () => number;
  private initialized = false;

  constructor(ctx: UserRoomsState, _env: Env, nowFn: () => number = () => Date.now()) {
    this.sql = ctx.storage.sql;
    this.nowFn = nowFn;
  }

  private ensureSchema(): void {
    if (this.initialized) return;
    this.sql.exec(`
      CREATE TABLE IF NOT EXISTS active_rooms (
        code       TEXT PRIMARY KEY,
        title      TEXT NOT NULL,
        read_only  INTEGER NOT NULL,
        created_at INTEGER NOT NULL,
        expires_at INTEGER NOT NULL
      )
    `);
    this.sql.exec(`
      CREATE TABLE IF NOT EXISTS user_profile (
        id           INTEGER PRIMARY KEY CHECK (id = 1),
        display_name TEXT NOT NULL,
        avatar_url   TEXT NOT NULL,
        updated_at   INTEGER NOT NULL
      )
    `);
    this.initialized = true;
  }

  private pruneExpired(now: number): void {
    this.sql.exec("DELETE FROM active_rooms WHERE expires_at <= ?", now);
  }

  private listActive(now: number): ActiveRoomSummary[] {
    this.pruneExpired(now);
    const rows = this.sql
      .exec(
        "SELECT code, title, read_only, created_at, expires_at FROM active_rooms ORDER BY created_at DESC",
      )
      .toArray();
    return rows.map((r) => ({
      code: String(r.code),
      title: String(r.title),
      readOnly: Number(r.read_only) !== 0,
      createdAt: Number(r.created_at),
      expiresAt: Number(r.expires_at),
    }));
  }

  async fetch(request: Request): Promise<Response> {
    this.ensureSchema();
    const url = new URL(request.url);
    const now = this.nowFn();

    if (url.pathname === "/profile") {
      if (request.method === "GET") {
        const row = this.sql
          .exec("SELECT display_name, avatar_url FROM user_profile WHERE id = 1")
          .toArray()[0];
        if (!row) {
          return Response.json({ displayName: null, avatarUrl: null });
        }
        return Response.json({
          displayName: String(row.display_name),
          avatarUrl: String(row.avatar_url),
        });
      }

      if (request.method === "PUT") {
        const body = (await request.json()) as {
          displayName?: string;
          avatarUrl?: string;
        };
        const displayName =
          typeof body.displayName === "string"
            ? body.displayName.trim().slice(0, 80)
            : "";
        if (!displayName) {
          return Response.json(
            { error: { code: "invalid_data", message: "displayName is required" } },
            { status: 400 },
          );
        }
        const avatarUrl =
          typeof body.avatarUrl === "string"
            ? body.avatarUrl.trim().slice(0, 2048)
            : "";
        this.sql.exec(
          "INSERT OR REPLACE INTO user_profile (id, display_name, avatar_url, updated_at) VALUES (1, ?, ?, ?)",
          displayName,
          avatarUrl,
          now,
        );
        return Response.json({ ok: true });
      }

      if (request.method === "DELETE") {
        this.sql.exec("DELETE FROM user_profile WHERE id = 1");
        return Response.json({ ok: true });
      }
    }

    if (request.method === "GET" && url.pathname === "/rooms") {
      return Response.json({ rooms: this.listActive(now) });
    }

    if (request.method === "POST" && url.pathname === "/rooms") {
      const body = (await request.json()) as {
        code: string;
        title: string;
        readOnly: boolean;
        createdAt: number;
        expiresAt: number;
        maxActiveRooms: number;
      };
      this.pruneExpired(now);
      const countRow = this.sql.exec("SELECT COUNT(*) AS cnt FROM active_rooms").toArray()[0];
      const count = Number(countRow?.cnt ?? 0);
      if (count >= body.maxActiveRooms) {
        return Response.json(
          {
            error: {
              code: "quota_exceeded",
              message: `Maximum of ${body.maxActiveRooms} active live rooms reached`,
            },
          },
          { status: 409 },
        );
      }
      this.sql.exec(
        "INSERT OR REPLACE INTO active_rooms (code, title, read_only, created_at, expires_at) VALUES (?, ?, ?, ?, ?)",
        body.code,
        body.title,
        body.readOnly ? 1 : 0,
        body.createdAt,
        body.expiresAt,
      );
      return Response.json({ ok: true }, { status: 201 });
    }

    const roomMatch = /^\/rooms\/([^/]+)$/.exec(url.pathname);
    if (roomMatch && roomMatch[1]) {
      const code = decodeURIComponent(roomMatch[1]);

      if (request.method === "PATCH") {
        const body = (await request.json()) as {
          title?: string;
          readOnly?: boolean;
          expiresAt?: number;
        };
        const existing = this.sql
          .exec("SELECT title, read_only, expires_at FROM active_rooms WHERE code = ?", code)
          .toArray()[0];
        if (!existing) {
          return Response.json({ ok: true });
        }
        const nextTitle = body.title !== undefined ? body.title : String(existing.title);
        const nextReadOnly =
          body.readOnly !== undefined ? (body.readOnly ? 1 : 0) : Number(existing.read_only);
        const nextExpiresAt =
          body.expiresAt !== undefined ? body.expiresAt : Number(existing.expires_at);
        this.sql.exec(
          "UPDATE active_rooms SET title = ?, read_only = ?, expires_at = ? WHERE code = ?",
          nextTitle,
          nextReadOnly,
          nextExpiresAt,
          code,
        );
        return Response.json({ ok: true });
      }

      if (request.method === "DELETE") {
        this.sql.exec("DELETE FROM active_rooms WHERE code = ?", code);
        return Response.json({ ok: true });
      }
    }

    return Response.json({ error: { code: "not_found", message: "Not found" } }, { status: 404 });
  }
}

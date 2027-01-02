import { Hono } from "hono";
import type { MongoClient } from "mongodb";
import {
  ClerkTokenVerifier,
  extractBearerToken,
  fetchClerkUserInfo,
  type TokenVerifier,
  type UserInfoFetcher,
} from "./auth";
import { LiveRoom } from "./collab/LiveRoom";
import { UserRooms } from "./collab/UserRooms";
import { connectMongo, MongoRepo, type CloudRepo } from "./db";
import { API_VERSION, getLimits, HttpError, type Env } from "./env";
import { SlidingWindowRateLimiter, type RateLimiter } from "./rateLimit";
import { accountRoutes } from "./routes/account";
import { boardRoutes } from "./routes/boards";
import { groupRoutes } from "./routes/groups";
import { groupInviteRoutes, inviteJoinRoutes } from "./routes/invites";
import { likeRoutes } from "./routes/likes";
import { liveRoutes } from "./routes/live";
import { S3ObjectStore, type ObjectStore } from "./storage";
import type { AppBindings } from "./util";

export { LiveRoom, UserRooms };

export interface AppDependencies {
  verifier?: TokenVerifier;
  getRepo?: (env: Env) => Promise<CloudRepo>;
  getStore?: (env: Env) => ObjectStore;
  rateLimiter?: RateLimiter;
  fetchUserInfo?: UserInfoFetcher;
}

const defaultVerifier = new ClerkTokenVerifier();
const defaultRateLimiter = new SlidingWindowRateLimiter();

function defaultGetStore(env: Env): ObjectStore {
  return new S3ObjectStore(env);
}

export function createApp(deps: AppDependencies = {}) {
  const verifier = deps.verifier ?? defaultVerifier;
  const getStore = deps.getStore ?? defaultGetStore;
  const rateLimiter = deps.rateLimiter ?? defaultRateLimiter;
  const fetchUserInfo = deps.fetchUserInfo ?? fetchClerkUserInfo;

  const app = new Hono<AppBindings>();

  // Security headers on every response (skip WebSocket 101 upgrades, whose headers are immutable)
  app.use("*", async (c, next) => {
    await next();
    if (c.res.status === 101) return;
    c.header("X-Content-Type-Options", "nosniff");
    c.header("X-Frame-Options", "DENY");
    c.header("Referrer-Policy", "no-referrer");
    c.header("Cache-Control", "no-store");
  });

  // Public health check
  app.get("/v1/health", (c) => {
    return c.json({ ok: true, version: API_VERSION });
  });

  // Protected /v1/* middleware
  app.use("/v1/*", async (c, next) => {
    if (c.req.path === "/v1/health") {
      return next();
    }
    const token = extractBearerToken(c.req.header("authorization"));
    const auth = await verifier.verify(token, c.env);
    const limits = getLimits(c.env);
    const isLiveRoute = c.req.path === "/v1/live" || c.req.path.startsWith("/v1/live/");

    let repoPromise: Promise<CloudRepo> | null = null;
    const mongo: { client: MongoClient | null } = { client: null };
    const getRequestRepo = (): Promise<CloudRepo> => {
      if (!repoPromise) {
        repoPromise = deps.getRepo
          ? deps.getRepo(c.env)
          : connectMongo(c.env).then(({ client, db }) => {
              mongo.client = client;
              return new MongoRepo(db);
            });
      }
      return repoPromise;
    };

    c.set("auth", auth);
    c.set("accessToken", token);
    c.set("getRepo", getRequestRepo);
    c.set("fetchUserInfo", fetchUserInfo);
    c.set("limits", limits);
    c.set("rateLimiter", rateLimiter);

    try {
      if (!isLiveRoute) {
        const [repo, store] = await Promise.all([
          getRequestRepo(),
          Promise.resolve().then(() => getStore(c.env)),
        ]);
        c.set("repo", repo);
        c.set("store", store);
      }
      await next();
    } finally {
      if (mongo.client) {
        const closing = mongo.client.close().catch(() => {});
        let ctx: { waitUntil?: (promise: Promise<unknown>) => void } | undefined;
        try {
          ctx = c.executionCtx;
        } catch {
          ctx = undefined;
        }
        if (ctx && typeof ctx.waitUntil === "function") {
          ctx.waitUntil(closing);
        } else {
          await closing;
        }
      }
    }
  });

  // Mount routes
  app.route("/v1", accountRoutes);
  app.route("/v1/groups", groupRoutes);
  app.route("/v1/groups", groupInviteRoutes);
  app.route("/v1/groups", boardRoutes);
  app.route("/v1/groups", likeRoutes);
  app.route("/v1/invites", inviteJoinRoutes);
  app.route("/v1/live", liveRoutes);

  app.notFound((c) => {
    return c.json(
      { error: { code: "not_found", message: "Route not found" } },
      404,
    );
  });

  app.onError((err, c) => {
    if (err instanceof HttpError) {
      if (err.retryAfterSeconds !== undefined) {
        c.header("Retry-After", String(err.retryAfterSeconds));
      }
      return c.json(
        { error: { code: err.code, message: err.message } },
        err.status as 400 | 401 | 403 | 404 | 409 | 413 | 429 | 500,
      );
    }

    console.error("Unhandled server error:", err);
    return c.json(
      { error: { code: "server_error", message: "Internal server error" } },
      500,
    );
  });

  return app;
}

const app = createApp();

export default {
  fetch(request: Request, env: Env, ctx: ExecutionContext): Promise<Response> | Response {
    return app.fetch(request, env, ctx);
  },
};

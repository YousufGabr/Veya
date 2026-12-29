import { HttpError } from "./env";

export interface RateLimitRule {
  limit: number;
  windowMs: number;
}

export interface RateLimitResult {
  allowed: boolean;
  remaining: number;
  retryAfterSeconds: number;
}

export interface RateLimiter {
  check(key: string, rule: RateLimitRule, now?: number): RateLimitResult;
  reset(): void;
}

const MAX_TRACKED_KEYS = 10_000;

export class SlidingWindowRateLimiter implements RateLimiter {
  private readonly buckets = new Map<string, number[]>();
  private lastPruneMs = 0;

  check(key: string, rule: RateLimitRule, now = Date.now()): RateLimitResult {
    if (now - this.lastPruneMs > 60_000 || this.buckets.size > MAX_TRACKED_KEYS) {
      this.prune(now, rule.windowMs);
      this.lastPruneMs = now;
    }

    const cutoff = now - rule.windowMs;
    const existing = this.buckets.get(key) ?? [];
    const active = existing.filter((ts) => ts > cutoff);

    if (active.length >= rule.limit) {
      const oldest = active[0] ?? now;
      const retryAfterMs = Math.max(1000, oldest + rule.windowMs - now);
      this.buckets.set(key, active);
      return {
        allowed: false,
        remaining: 0,
        retryAfterSeconds: Math.ceil(retryAfterMs / 1000),
      };
    }

    active.push(now);
    this.buckets.set(key, active);
    return {
      allowed: true,
      remaining: Math.max(0, rule.limit - active.length),
      retryAfterSeconds: 0,
    };
  }

  reset(): void {
    this.buckets.clear();
    this.lastPruneMs = 0;
  }

  private prune(now: number, maxWindowMs: number): void {
    const cutoff = now - Math.max(maxWindowMs, 60_000);
    for (const [key, timestamps] of this.buckets) {
      const active = timestamps.filter((ts) => ts > cutoff);
      if (active.length === 0) {
        this.buckets.delete(key);
      } else {
        this.buckets.set(key, active);
      }
    }
    if (this.buckets.size > MAX_TRACKED_KEYS) {
      const overflow = this.buckets.size - MAX_TRACKED_KEYS;
      let removed = 0;
      for (const key of this.buckets.keys()) {
        this.buckets.delete(key);
        if (++removed >= overflow) break;
      }
    }
  }
}

export const RATE_LIMIT_RULES = {
  inviteJoinUser: { limit: 10, windowMs: 60_000 } satisfies RateLimitRule,
  inviteJoinIp: { limit: 20, windowMs: 60_000 } satisfies RateLimitRule,
  boardPrepareUser: { limit: 30, windowMs: 60_000 } satisfies RateLimitRule,
  boardLikeUser: { limit: 60, windowMs: 60_000 } satisfies RateLimitRule,
  liveRoomCreateUser: { limit: 10, windowMs: 600_000 } satisfies RateLimitRule,
  liveRoomJoinUser: { limit: 20, windowMs: 60_000 } satisfies RateLimitRule,
  liveRoomJoinIp: { limit: 40, windowMs: 60_000 } satisfies RateLimitRule,
  liveAssetPrepareUser: { limit: 60, windowMs: 60_000 } satisfies RateLimitRule,
};

export function enforceRateLimit(
  limiter: RateLimiter,
  key: string,
  rule: RateLimitRule,
  now?: number,
): void {
  const result = limiter.check(key, rule, now);
  if (!result.allowed) {
    throw new HttpError(
      429,
      "rate_limited",
      "Too many requests. Please try again shortly.",
      result.retryAfterSeconds,
    );
  }
}

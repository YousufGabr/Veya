import { createRemoteJWKSet, jwtVerify, type JWTPayload } from "jose";
import { HttpError, type Env } from "./env";

export const DEFAULT_DISPLAY_NAME = "Whiteboard User";

export interface AuthClaims {
  userId: string;
  displayName: string;
  email: string;
  avatarUrl: string;
}

export interface UserInfoProfile {
  displayName?: string;
  email?: string;
  avatarUrl?: string;
}

export type UserInfoFetcher = (
  token: string,
  env: Env,
) => Promise<UserInfoProfile | null>;

export interface TokenVerifier {
  verify(token: string, env: Env): Promise<AuthClaims>;
}

const jwksCache = new Map<string, ReturnType<typeof createRemoteJWKSet>>();

function getJwks(issuer: string): ReturnType<typeof createRemoteJWKSet> {
  const normalized = issuer.replace(/\/+$/, "");
  const cached = jwksCache.get(normalized);
  if (cached) return cached;
  const jwks = createRemoteJWKSet(new URL(`${normalized}/.well-known/jwks.json`));
  jwksCache.set(normalized, jwks);
  return jwks;
}

function sanitizeAvatarUrl(raw: unknown): string {
  if (typeof raw !== "string" || raw.length === 0 || raw.length > 2048) {
    return "";
  }
  try {
    const parsed = new URL(raw);
    if (parsed.protocol === "https:" || parsed.protocol === "http:") {
      return parsed.toString();
    }
  } catch {
    // Invalid URL ignored
  }
  return "";
}

function deriveDisplayName(payload: JWTPayload, email: string): string {
  const candidates: unknown[] = [
    payload.name,
    [payload.given_name, payload.family_name]
      .filter((v): v is string => typeof v === "string" && v.trim().length > 0)
      .join(" "),
    payload.preferred_username,
    email.includes("@") ? email.split("@")[0] : "",
  ];
  for (const candidate of candidates) {
    if (typeof candidate === "string") {
      const trimmed = candidate.trim();
      if (trimmed.length > 0) {
        return trimmed.slice(0, 80);
      }
    }
  }
  return DEFAULT_DISPLAY_NAME;
}

export async function fetchClerkUserInfo(
  token: string,
  env: Env,
  fetchFn: typeof fetch = fetch,
): Promise<UserInfoProfile | null> {
  const issuer = env.CLERK_ISSUER?.trim().replace(/\/+$/, "");
  if (!issuer || !token) return null;
  try {
    const res = await fetchFn(`${issuer}/oauth/userinfo`, {
      headers: {
        Authorization: `Bearer ${token}`,
        Accept: "application/json",
      },
      signal: AbortSignal.timeout(5000),
    });
    if (!res.ok) return null;
    const data = (await res.json()) as unknown;
    if (!data || typeof data !== "object" || Array.isArray(data)) return null;
    const payload = data as JWTPayload;
    const email =
      typeof payload.email === "string" ? payload.email.trim().slice(0, 320) : "";
    const avatarUrl = sanitizeAvatarUrl(payload.picture);
    const derived = deriveDisplayName(payload, email);
    return {
      displayName: derived !== DEFAULT_DISPLAY_NAME ? derived : undefined,
      email: email || undefined,
      avatarUrl: avatarUrl || undefined,
    };
  } catch {
    return null;
  }
}

export function claimsFromPayload(payload: JWTPayload): AuthClaims {
  const sub = typeof payload.sub === "string" ? payload.sub.trim() : "";
  if (!sub || sub.length > 128) {
    throw new HttpError(401, "unauthorized", "Token is missing a valid subject claim");
  }
  const email =
    typeof payload.email === "string" ? payload.email.trim().slice(0, 320) : "";
  const displayName = deriveDisplayName(payload, email);
  const avatarUrl = sanitizeAvatarUrl(payload.picture);
  return { userId: sub, displayName, email, avatarUrl };
}

export function extractBearerToken(headerValue: string | undefined): string {
  if (!headerValue) {
    throw new HttpError(401, "unauthorized", "Missing Authorization header");
  }
  const match = /^Bearer\s+(\S+)$/i.exec(headerValue.trim());
  if (!match || !match[1]) {
    throw new HttpError(401, "unauthorized", "Malformed Authorization header");
  }
  return match[1];
}

export class ClerkTokenVerifier implements TokenVerifier {
  async verify(token: string, env: Env): Promise<AuthClaims> {
    const issuer = env.CLERK_ISSUER?.trim().replace(/\/+$/, "");
    if (!issuer) {
      throw new HttpError(500, "server_error", "CLERK_ISSUER is not configured");
    }
    try {
      const jwks = getJwks(issuer);
      const options: Parameters<typeof jwtVerify>[2] = {
        issuer,
        algorithms: ["RS256"],
      };
      const audience = env.CLERK_AUDIENCE?.trim();
      if (audience) {
        options.audience = audience;
      }
      const { payload } = await jwtVerify(token, jwks, options);
      return claimsFromPayload(payload);
    } catch (err) {
      if (err instanceof HttpError) throw err;
      throw new HttpError(401, "unauthorized", "Invalid or expired token");
    }
  }
}

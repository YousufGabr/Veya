import { AwsClient } from "aws4fetch";
import { HttpError, type Env } from "./env";

export interface ObjectHead {
  contentLength: number;
  contentType: string;
}

export interface ObjectStore {
  presignPut(
    key: string,
    contentType: string,
    contentLength: number,
    ttlSeconds: number,
  ): Promise<string>;
  presignGet(key: string, ttlSeconds: number): Promise<string>;
  head(key: string): Promise<ObjectHead | null>;
  delete(key: string): Promise<void>;
}

function encodeObjectKey(key: string): string {
  return key
    .replace(/^\/+/, "")
    .split("/")
    .map((segment) => encodeURIComponent(segment))
    .join("/");
}

export class S3ObjectStore implements ObjectStore {
  private readonly client: AwsClient;
  private readonly baseUrl: string;

  constructor(env: Env) {
    const rawEndpoint = env.S3_ENDPOINT?.trim().replace(/\/+$/, "") ?? "";
    const endpoint = rawEndpoint
      ? (/^https?:\/\//i.test(rawEndpoint) ? rawEndpoint : `https://${rawEndpoint}`)
      : "";
    const region = env.S3_REGION?.trim();
    const bucket = env.S3_BUCKET?.trim();
    const accessKeyId = env.S3_ACCESS_KEY_ID?.trim();
    const secretAccessKey = env.S3_SECRET_ACCESS_KEY?.trim();

    if (!endpoint || !region || !bucket || !accessKeyId || !secretAccessKey) {
      throw new HttpError(
        500,
        "server_error",
        "S3 object storage configuration is incomplete",
      );
    }

    this.client = new AwsClient({
      accessKeyId,
      secretAccessKey,
      service: "s3",
      region,
    });
    this.baseUrl = `${endpoint}/${encodeURIComponent(bucket)}`;
  }

  private objectUrl(key: string): URL {
    return new URL(`${this.baseUrl}/${encodeObjectKey(key)}`);
  }

  async presignPut(
    key: string,
    contentType: string,
    contentLength: number,
    ttlSeconds: number,
  ): Promise<string> {
    const url = this.objectUrl(key);
    url.searchParams.set("X-Amz-Expires", String(Math.max(1, Math.min(3600, ttlSeconds))));
    const req = new Request(url.toString(), {
      method: "PUT",
      headers: {
        "Content-Type": contentType,
        "Content-Length": String(contentLength),
      },
    });
    const signed = await this.client.sign(req, {
      aws: { signQuery: true, allHeaders: true },
    });
    return signed.url;
  }

  async presignGet(key: string, ttlSeconds: number): Promise<string> {
    const url = this.objectUrl(key);
    url.searchParams.set("X-Amz-Expires", String(Math.max(1, Math.min(3600, ttlSeconds))));
    const req = new Request(url.toString(), { method: "GET" });
    const signed = await this.client.sign(req, {
      aws: { signQuery: true },
    });
    return signed.url;
  }

  private async presignMethod(
    method: "HEAD" | "DELETE",
    key: string,
    ttlSeconds: number,
  ): Promise<string> {
    const url = this.objectUrl(key);
    url.searchParams.set("X-Amz-Expires", String(Math.max(1, Math.min(3600, ttlSeconds))));
    const req = new Request(url.toString(), { method });
    const signed = await this.client.sign(req, {
      aws: { signQuery: true },
    });
    return signed.url;
  }

  private static normalizeType(raw: string | null): string {
    return (raw ?? "").split(";")[0]?.trim().toLowerCase() ?? "";
  }

  private static parseContentLength(raw: string | null): number | null {
    if (raw === null) return null;
    const trimmed = raw.trim();
    if (!/^\d+$/.test(trimmed)) return null;
    const value = Number.parseInt(trimmed, 10);
    return Number.isSafeInteger(value) && value >= 0 ? value : null;
  }

  private static parseContentRangeTotal(raw: string | null): number | null {
    if (raw === null) return null;
    const match = /^bytes\s+(?:\d+-\d+|\*)\/(\d+)$/i.exec(raw.trim());
    if (!match || !match[1]) return null;
    const value = Number.parseInt(match[1], 10);
    return Number.isSafeInteger(value) && value >= 0 ? value : null;
  }

  async head(key: string): Promise<ObjectHead | null> {
    // 1. Try query-presigned HEAD first (signs only host; avoids edge header mutation).
    try {
      const headUrl = await this.presignMethod("HEAD", key, 60);
      const res = await fetch(headUrl, { method: "HEAD" });
      try {
        if (res.status === 404) return null;
        if (res.ok) {
          const contentLength = S3ObjectStore.parseContentLength(res.headers.get("content-length"));
          if (contentLength !== null) {
            return {
              contentLength,
              contentType: S3ObjectStore.normalizeType(res.headers.get("content-type")),
            };
          }
        }
      } finally {
        await res.body?.cancel().catch(() => {});
      }
    } catch (err) {
      console.error("Storage presigned HEAD failed, trying Range GET fallback:", key, err);
    }

    // 2. Fallback: presigned GET with Range: bytes=0-0 (handles Cloudflare-proxied B2 HEAD stripping Content-Length).
    const getUrl = await this.presignGet(key, 60);
    const res = await fetch(getUrl, {
      method: "GET",
      headers: { Range: "bytes=0-0" },
    });
    try {
      if (res.status === 404) return null;
      const contentType = S3ObjectStore.normalizeType(res.headers.get("content-type"));

      if (res.status === 206 || res.status === 416) {
        const total = S3ObjectStore.parseContentRangeTotal(res.headers.get("content-range"));
        if (total !== null) {
          return { contentLength: total, contentType };
        }
      }

      if (res.status === 200) {
        const contentLength = S3ObjectStore.parseContentLength(res.headers.get("content-length"));
        if (contentLength !== null) {
          return { contentLength, contentType };
        }
      }

      console.error("Storage HEAD/Range fallback failed:", {
        key,
        status: res.status,
        headers: Object.fromEntries(res.headers.entries()),
      });
      throw new HttpError(
        500,
        "server_error",
        `Storage HEAD failed (${res.status})`,
      );
    } finally {
      await res.body?.cancel().catch(() => {});
    }
  }

  async delete(key: string): Promise<void> {
    const deleteUrl = await this.presignMethod("DELETE", key, 60);
    const res = await fetch(deleteUrl, { method: "DELETE" });
    try {
      if (res.status === 404 || res.status === 204 || res.ok) return;
      throw new HttpError(500, "server_error", `Storage DELETE failed (${res.status})`);
    } finally {
      await res.body?.cancel().catch(() => {});
    }
  }
}

export async function deleteObjectsBestEffort(
  store: ObjectStore,
  keys: Iterable<string>,
): Promise<void> {
  const unique = new Set(keys);
  await Promise.allSettled(
    [...unique]
      .filter((k) => k.length > 0)
      .map((k) => store.delete(k)),
  );
}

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
    const endpoint = env.S3_ENDPOINT?.trim().replace(/\/+$/, "");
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

  async head(key: string): Promise<ObjectHead | null> {
    const url = this.objectUrl(key);
    const res = await this.client.fetch(url.toString(), { method: "HEAD" });
    if (res.status === 404) return null;
    if (!res.ok) {
      throw new HttpError(500, "server_error", `Storage HEAD failed (${res.status})`);
    }
    const rawLen = res.headers.get("content-length");
    const contentLength = rawLen !== null ? Number.parseInt(rawLen, 10) : Number.NaN;
    if (!Number.isSafeInteger(contentLength) || contentLength < 0) {
      throw new HttpError(500, "server_error", "Storage HEAD returned invalid Content-Length");
    }
    const contentType = (res.headers.get("content-type") ?? "").split(";")[0]?.trim().toLowerCase() ?? "";
    return { contentLength, contentType };
  }

  async delete(key: string): Promise<void> {
    const url = this.objectUrl(key);
    const res = await this.client.fetch(url.toString(), { method: "DELETE" });
    if (res.status === 404 || res.ok) return;
    throw new HttpError(500, "server_error", `Storage DELETE failed (${res.status})`);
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

import type { ObjectHead, ObjectStore } from "../../src/storage";

export class InMemoryObjectStore implements ObjectStore {
  readonly objects = new Map<string, ObjectHead>();

  putSimulated(key: string, contentLength: number, contentType: string): void {
    this.objects.set(key, { contentLength, contentType });
  }

  async presignPut(
    key: string,
    contentType: string,
    contentLength: number,
    ttlSeconds: number,
  ): Promise<string> {
    const params = new URLSearchParams({
      method: "PUT",
      contentType,
      contentLength: String(contentLength),
      expires: String(ttlSeconds),
    });
    return `https://mock-s3.local/${encodeURI(key)}?${params.toString()}`;
  }

  async presignGet(key: string, ttlSeconds: number): Promise<string> {
    return `https://mock-s3.local/${encodeURI(key)}?method=GET&expires=${ttlSeconds}`;
  }

  async head(key: string): Promise<ObjectHead | null> {
    const obj = this.objects.get(key);
    return obj ? { ...obj } : null;
  }

  async delete(key: string): Promise<void> {
    this.objects.delete(key);
  }
}

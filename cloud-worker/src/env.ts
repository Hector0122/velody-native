export interface Env {
  BUCKET: R2Bucket
  DB: D1Database
  R2_BUCKET_NAME: string
  API_TOKEN?: string
  R2_ACCOUNT_ID?: string
  R2_ACCESS_KEY_ID?: string
  R2_SECRET_ACCESS_KEY?: string
  /** Buzón de Vital (service binding a vital-cloud, entrypoint "Buzon"). Sin él, /v1/vital responde 503. */
  VITAL?: BuzonVital
}

/** Lo que expone el buzón de Vital (vital_frontend, cloud-worker/src/buzon.ts). */
export interface BuzonVital {
  dejar(aviso: {
    app: string
    ref: string
    actividad: string
    fecha?: string
    duracionMin?: number
    nota?: string
  }): Promise<{ ok: true; id: string; nuevo: boolean } | { ok: false; motivo: string }>
}

import { describe, expect, it } from 'vitest'
import { createHarness } from './fakes'
import type { BuzonVital } from '../src/env'

function conVital(responde: BuzonVital['dejar'] = async () => ({ ok: true, id: 'velody-x', nuevo: true })) {
  const h = createHarness()
  const avisos: unknown[] = []
  h.env.VITAL = {
    async dejar(a) {
      avisos.push(a)
      return responde(a)
    }
  }
  return { h, avisos }
}

describe('POST /v1/vital', () => {
  it('manda la grabación al buzón de Vital como música', async () => {
    const { h, avisos } = conVital()
    const res = await h.call('POST', '/v1/vital', { ref: 'toma-123', minutos: 12, cancion: 'Persiana americana', fecha: '2026-12-29' })
    expect(res.status).toBe(200)
    expect(await res.json()).toEqual({ ok: true, nuevo: true })
    expect(avisos).toEqual([
      { app: 'velody', ref: 'toma-123', actividad: 'música', fecha: '2026-12-29', duracionMin: 12, nota: 'Grabé en Velody: Persiana americana' }
    ])
  })

  it('pide la llave como todo lo demás', async () => {
    const { h, avisos } = conVital()
    expect((await h.call('POST', '/v1/vital', { ref: 'x', minutos: 1 }, null)).status).toBe(401)
    expect(avisos).toEqual([])
  })

  it('rechaza lo raro sin llamar a Vital', async () => {
    const { h, avisos } = conVital()
    for (const mal of [{}, { ref: 'a b', minutos: 1 }, { ref: 'x', minutos: 0 }, { ref: 'x', minutos: 5000 }, { ref: 'x', minutos: 1, fecha: 'hoy' }])
      expect((await h.call('POST', '/v1/vital', mal)).status).toBe(400)
    expect(avisos).toEqual([])
  })

  it('sin el binding, o si Vital falla o lo rechaza, responde error (la app lo ignora)', async () => {
    expect((await createHarness().call('POST', '/v1/vital', { ref: 'x', minutos: 3 })).status).toBe(503)
    const caido = conVital(async () => {
      throw new Error('caído')
    })
    expect((await caido.h.call('POST', '/v1/vital', { ref: 'x', minutos: 3 })).status).toBe(502)
    const sinActividad = conVital(async () => ({ ok: false, motivo: 'sin-actividad' }))
    expect((await sinActividad.h.call('POST', '/v1/vital', { ref: 'x', minutos: 3 })).status).toBe(422)
  })
})

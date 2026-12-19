# Diario de diagnóstico Zigbee

Cada registro conserva tipo, IEEE (0 si desconocido), dirección corta (0xffff si desconocida), tiempo de actividad, reloj UTC cuando sea válido e identificador del arranque. Los campos `arg0` y `arg1` dependen del tipo. El registro es acotado y puede perder entradas si se llena; no sustituye una captura de radio. No se guardan credenciales ni valores de órdenes.

| Tipo | arg0 | arg1 |
| --- | --- | --- |
| ANNOUNCE | capacidades anunciadas | 0 |
| UPDATE | estado ZDO | acción trust center |
| LEAVE | indicador rejoin | 0 |
| UNAVAILABLE | edad del último contacto en ms; `0xffffffff` desconocida | bits: sleepy=1, online=2, sonda pendiente=4, antes de actuar; métricas de enlace en bits 8–24 según se indica debajo; `0xffffffff` indica dispositivo desconocido |
| PROBE | edad del último contacto en ms | endpoint en bits 24–31, cluster en 8–23, byte bajo del atributo en 0–7; `0xffffffff` significa sin ruta de lectura |
| OFFLINE_TIMEOUT | edad del último contacto en ms | 1 si había sonda pendiente, 0 si no |
| ONLINE | edad del contacto anterior en ms; `0xffffffff` desconocida | bit 0: 0 por contacto, 1 por cambio de disponibilidad; métricas de enlace en bits 8–24 según se indica debajo |
| ADDRESS_CHANGE | dirección corta anterior | 0; la dirección del registro es la nueva |
| TX_FAIL | estado de envío bruto | TSN en bits 16–23, endpoint origen en 8–15 y destino en 0–7; IEEE desconocido |
| COMMAND_TIMEOUT / COMMAND_OBSERVED | ticket local del seguimiento | endpoint en bits 8–15 y enviado al stack en bit 0; dirección corta desconocida |

Un evento de transmisión fallida refleja el estado que comunica el stack, no identifica por sí mismo la causa física. Una observación registra que llegó el estado esperado dentro de la ventana de seguimiento: no demuestra que esa orden lo causara. Un timeout de observación no prueba que la orden no llegara. No hay correlación TSN/ticket y no debe inferirse.

## Consultar

La consulta es de solo lectura y no necesita cliente permanente ni conexión a la consola:

```sh
python3 tools/diagnostico.py
python3 tools/diagnostico.py --ieee A4C1389E2111015E
python3 tools/diagnostico.py --json
```

La dirección predeterminada es `esp32-zigbee.local`; `--host` permite seleccionar otro nombre de coordinador. La salida JSON es la respuesta completa de `GET http://esp32-zigbee.local:8080/api/diagnostics`. El filtro IEEE solo selecciona registros con ese IEEE exacto: **excluye las transmisiones fallidas cuyo IEEE se desconoce**, que solo tienen dirección NWK. Consulta el diario completo para ellas y coteja la NWK con anuncios y cambios de dirección. La correspondencia no es necesariamente inequívoca porque las direcciones pueden cambiar o reutilizarse.

La hora se muestra en UTC cuando el reloj del coordinador es válido; si no, se indica como no disponible. El criterio es únicamente que el reloj alcance 2024: no confirma sincronización SNTP ni garantiza que la fecha sea correcta. `boot_id` identifica el arranque y `uptime_ms` es el tiempo transcurrido en ese arranque, no una fecha; el contador de 32 bits da la vuelta aproximadamente cada 49,7 días. Los registros se muestran en el orden suministrado por el coordinador. Eventos agrupados incluyen número de repeticiones y datos del primero y del último; los tiempos absolutos del primero no se reconstruyen.

La capacidad es de 48 registros; `overwritten` cuenta registros antiguos desplazados, `dropped` entradas descartadas al no caber en la cola y `storage_errors` fallos observados de almacenamiento desde el último arranque. `storage_errors` es volátil; `dropped` se guarda en el siguiente volcado desencadenado por un evento. Un contador cero no demuestra que todos los sucesos se hayan observado. Los cambios se guardan en memoria no volátil periódicamente, aproximadamente cada 30 segundos si hay actividad: un corte de alimentación puede perder los últimos eventos aún no guardados. La API puede responder temporalmente no disponible durante la carga inicial. No se registran continuamente las tramas de radio y el diario no permite por sí solo atribuir un corte a la señal o al equipo.

Para reducir el desgaste y preservar espacio, las ráfagas de errores de envío y avisos de indisponibilidad equivalentes para un mismo dispositivo se agrupan, incluso si se intercalan. Se conserva el primer y último dato y el número de repeticiones; no se conserva el orden exacto dentro de la ráfaga. Una transición del dispositivo corta la agrupación. Aun así, una ráfaga prolongada de sucesos distintos puede desplazar registros anteriores.

En ONLINE y UNAVAILABLE, `arg1` bit 24 indica si hay métricas de radio guardadas; si está activo, bits 8–15 contienen el último LQI conocido y bits 16–23 el último RSSI conocido como entero de 8 bits con signo (valores 128–255 representan -128 a -1). Son muestras anteriores o actuales almacenadas por el coordinador, sin marca de tiempo propia: no prueban la calidad en el instante del fallo. Si bit 24 no está activo, los campos de LQI y RSSI no contienen información válida. El valor completo `0xffffffff` en UNAVAILABLE identifica dispositivo desconocido y no debe interpretarse como métricas.

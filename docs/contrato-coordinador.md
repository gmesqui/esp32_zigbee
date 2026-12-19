# Contrato del coordinador

Desde `coord-20261216.1`, cualquier cliente de la LAN de desarrollo puede consultar y modificar la configuración, controlar actuadores y cargar firmware sin iniciar sesión. El coordinador ignora las credenciales guardadas por versiones anteriores. El panel, Homebridge y el puente HomeKit usan el mismo WebSocket sin contraseña ni token.

El protocolo JSON conserva la versión 1. `hello_ack.data.features` anuncia `inventory_stream`, `state_stream`, `commands`, `ack`, `observed_commands` y `endpoint_ids`. Los mensajes heredados `authorize` consultan el permiso de la conexión.

El restablecimiento de red exige `X-Confirm-Action: zigbee-factory-reset`. Para borrar solo la caché se usa `X-Confirm-Action: erase-device-cache`. El panel añade cada cabecera después de confirmar esa acción. El servidor responde HTTP 409 si falta la confirmación correspondiente.

La [actualización OTA](ota-ethernet.md) acepta un único binario ESP-IDF con SHA-256 integrado. El identificador de arranque evita repetir una carga tras reiniciar.

## Inventario y endpoints

Una captura anuncia una generación común en inventario y estado. Cada fragmento contiene como máximo una identidad lógica, dentro de una trama inferior a 8192 bytes. El último fragmento de cada flujo lleva `final:true`. Ante un fallo de memoria o transmisión, se abandona el flujo; los clientes aplican únicamente capturas completas. El coordinador puede enviar los diagnósticos extensos por `/api/status` y entregar la identidad, el nombre y las capacidades en un registro WS compacto. Un dispositivo aún en entrevista aparece con `interview_pending:true`. Sus servicios existentes se conservan hasta que termine la entrevista.

Para cada clúster, el IEEE actual identifica el endpoint con el número más bajo que ofrece ese clúster. Los canales repetidos se anuncian como `0x<16 hex>/ep/<n>`. Por ejemplo, si los endpoints 1 y 4 ofrecen OnOff, el IEEE controla el 1 e `IEEE/ep/4` controla el 4. Las capacidades distintas de un mismo dispositivo permanecen agrupadas bajo el IEEE. Los mensajes de pérdida de disponibilidad o baja del IEEE afectan a toda la familia.

## Confirmaciones y pérdida de eventos

El `ack` acredita recepción de la solicitud. Para un `set`, `cmd_result` devuelve `status: "ok", applied: true, confirmed: true` exclusivamente después del despacho por radio y de una lectura o reporte nuevo del mismo dispositivo, endpoint y valor. Se admite una escritura pendiente por canal. El plazo del coordinador es 4,5 s. Al expirar devuelve `observation_timeout`; la posición física final puede ser desconocida. Las respuestas se entregan a la sesión original. Una orden `get` aceptada para su lectura devuelve `status: "accepted", applied: false` y la lectura confirmada se incorpora al flujo del modelo.

Cuando la cola pierde eventos, el coordinador señala `event:capture_gap` y envía una nueva captura. Esto recupera el estado actual. El histórico conserva una banda en las transiciones perdidas. Las lecturas de luz y presión y los datos recogidos con firmware anterior se describen en la [guía del histórico](../zigbee-history/README.md).

## Comprobación local

Con ESP-IDF 5.5.3 activo y un compilador C de host, ejecuta `python tools/test_gateway_host.py`. La prueba enlaza el protocolo, las acciones, el modelo, la persistencia y el control de acceso de producción con NVS, reloj, red y radio simulados. Las pruebas de migración OTA y del candidato C5/C6 se describen en la [guía OTA](ota-ethernet.md).

## Redescubrimiento de una dirección IEEE

La herramienta solicita al coordinador buscar un dispositivo por su IEEE sin abrir la admisión. Comprueba el IEEE del coordinador antes de enviar la petición.

```sh
python tools/rediscover.py esp32-zigbee.local "$COORDINADOR" "$DISPOSITIVO"
```

El servicio del puerto 8082 acepta `POST /rediscover` sin cuerpo, con la cabecera `X-IEEE` de 16 dígitos hexadecimales. Como el resto del acceso en esta versión, está disponible en la LAN sin credenciales. La aceptación solo indica que se inició la búsqueda. Sigue la consola TCP en `esp32-zigbee.local:2323` y comprueba `REDISCOVER verified` y una lectura posterior. El coordinador verifica la dirección mediante una consulta inversa antes de actualizarla. Hay cuatro solicitudes simultáneas como máximo y cada una caduca a los 75 segundos. La operación no puede reincorporar equipos sin alimentación o que ya hayan abandonado la red.

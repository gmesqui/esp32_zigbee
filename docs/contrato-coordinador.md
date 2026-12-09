# Lecturas, órdenes y recuperación del coordinador

La versión `coord-20261201.1` mantiene el protocolo JSON 1 y las rutas del panel y del WebSocket. `hello_ack.data.server_version` identifica la versión en ejecución y `features` anuncia `observed_commands`, `endpoint_ids`, `operator_token` y `ws_authorize`. La herramienta OTA permite verificar también el chip y la huella de la imagen.

## Autorización en la LAN

Los paneles, el histórico y los clientes WS pueden leer el estado desde Ethernet. El primer arranque genera un token de operador aleatorio de 32 bytes y lo guarda en NVS. Si falla el acceso a la clave, las escrituras remotas quedan deshabilitadas. La consola física muestra el token hexadecimal al pulsar `k`. La consola TCP admite consultas de diagnóstico 1–5 y ayuda; las operaciones interactivas y la recuperación del token se realizan en la consola física.

El navegador pide el token al solicitar una escritura y lo conserva en memoria mientras se mantiene abierta la página. Los clientes HTTP envían la cabecera `Authorization: Bearer <token>` en los cambios de configuración, admisión, mantenimiento, reinicio y restablecimiento. Los clientes WS que controlan actuadores envían la misma cabecera al abrir la conexión. Un token incorrecto permite suscribirse pero las operaciones de escritura devuelven `unauthorized`. Se mantiene HTTP/WS en la LAN de confianza; el token viaja por ese transporte. La OTA conserva su comprobación de firma y desafío independiente.

En un navegador que no admite cabeceras en el constructor WebSocket, el cliente puede enviar un mensaje `authorize` con `data.token`. El coordinador devuelve `authorize_result` con el `reply_to` de la solicitud y `data.authorized`. Una solicitud `authorize` con `data:{}` consulta el permiso actual. Un token incorrecto revoca el permiso de esa conexión. Al cerrar el socket se pierde la autorización, incluso si la siguiente conexión recibe el mismo descriptor.

El restablecimiento de la red exige además `X-Confirm-Action: zigbee-factory-reset`. Para borrar solo la caché se usa `X-Confirm-Action: erase-device-cache`. El panel añade cada cabecera después de confirmar esa acción. El servidor responde HTTP 409 si falta la confirmación correspondiente.

Para migrar, configura el token en la administración del C5 y en el campo `writeToken` de Homebridge. El histórico no necesita credenciales de operador.

## Inventario y endpoints

Una captura anuncia una generación común en inventario y estado. Cada fragmento contiene como máximo una identidad lógica, dentro de una trama inferior a 8192 bytes. El último fragmento de cada flujo lleva `final:true`. Ante un fallo de memoria o transmisión, se abandona el flujo; los clientes aplican únicamente capturas completas. El coordinador puede enviar los diagnósticos extensos por `/api/status` y entregar la identidad, el nombre y las capacidades en un registro WS compacto. Un dispositivo aún en entrevista aparece con `interview_pending:true`. Sus servicios existentes se conservan hasta que termine la entrevista.

Para cada clúster, el IEEE actual identifica el endpoint con el número más bajo que ofrece ese clúster. Los canales repetidos se anuncian como `0x<16 hex>/ep/<n>`. Por ejemplo, si los endpoints 1 y 4 ofrecen OnOff, el IEEE controla el 1 e `IEEE/ep/4` controla el 4. Las capacidades distintas de un mismo dispositivo permanecen agrupadas bajo el IEEE. Los mensajes de pérdida de disponibilidad o baja del IEEE afectan a toda la familia.

## Confirmaciones y pérdida de eventos

El `ack` acredita recepción de la solicitud. Para un `set`, `cmd_result` devuelve `status: "ok", applied: true, confirmed: true` exclusivamente después del despacho por radio y de una lectura o reporte nuevo del mismo dispositivo, endpoint y valor. Se admite una escritura pendiente por canal. El plazo del coordinador es 4,5 s. Al expirar devuelve `observation_timeout`; la posición física final puede ser desconocida. Las respuestas se entregan a la sesión original. Una orden `get` aceptada para su lectura devuelve `status: "accepted", applied: false` y la lectura confirmada se incorpora al flujo del modelo.

Cuando la cola pierde eventos, el coordinador señala `event:capture_gap` y envía una nueva captura. Esto recupera el estado actual. El histórico conserva una banda en las transiciones perdidas. Las lecturas de luz y presión y los datos recogidos con firmware anterior se describen en la [guía del histórico](../zigbee-history/README.md).

## Comprobación local

Con ESP-IDF 5.5.3 activo y un compilador C de host, ejecuta `python tools/test_gateway_host.py`. La prueba enlaza el protocolo, las acciones, el modelo, la persistencia y el control de acceso de producción con NVS, reloj, red y radio simulados. Las pruebas de migración OTA y del candidato C5/C6 se describen en la [guía OTA](ota-ethernet.md).

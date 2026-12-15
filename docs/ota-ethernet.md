# Actualizar el coordinador Zigbee por Ethernet

El panel del coordinador C5 y C6 permite instalar firmware firmado por Ethernet en el puerto 8080. También se conserva la herramienta de línea de comandos en el puerto 8082. Ambos métodos escriben en la partición inactiva y comprueban producto, chip y firma de publicación antes de seleccionar el nuevo arranque. Solo puede haber una carga a la vez.

## Instalar un binario prefirmado desde el panel

1. Abre el panel en la LAN de confianza y entra en **Configuración → Actualizar firmware**. Comprueba el chip y la versión en ejecución.
2. Selecciona la aplicación `esp32_zigbee3.bin` de ese chip y su archivo `esp32_zigbee3.bin.sig`. Pulsa **Instalar y reiniciar**. La sesión con contraseña del panel autoriza la carga; el coordinador valida la firma ECDSA del archivo. El equipo de publicación conserva la clave privada.
3. Espera el mensaje **Actualización confirmada**. El progreso al 100 % indica que se enviaron los bytes. Después, el panel comprueba un identificador de arranque nuevo, la partición esperada, la versión, la huella completa del ELF y la confirmación del coordinador. Si la conexión se interrumpe, usa **Comprobar estado** para consultar el resultado antes de iniciar otra carga.
4. Comprueba que se mantienen el canal, el PAN y los IEEE. Un informe o una lectura nueva de un dispositivo conocido acredita comunicación por radio después de la actualización.

## Prueba física del 9 de diciembre de 2026

El C6 de 4 MiB pasó primero de la tabla `factory` a `coord-20261201.1` por USB. Con la OTA habilitada se instalaron dos imágenes firmadas por Ethernet. La herramienta existente instaló `coord-20261209.rc1` en `ota_1`. Desde su panel, Chromium envió el binario prefirmado de 1.234.432 bytes y su firma. El servidor respondió HTTP 200 y el navegador confirmó `coord-20261209.1` en `ota_0`. La huella del ELF devuelta por la placa fue `79f84b7e4c058bb4df32a85766786df2f2583c3f366a6834546222388d8f86e6`.

Los tres IEEE, el canal 14, el PAN 0x256B, el PAN extendido y la identidad del coordinador coincidieron antes y después, con la admisión cerrada. A los 52 segundos del arranque final, el SNZB-02D ya había enviado cuatro informes con cambios y dos sin cambios, y el coordinador había recibido dos respuestas de lectura. El TS0601 y el ZBMINIL2 permanecían fuera de línea. La compilación C5 y su firma se verificaron en el ordenador. El rollback forzado en placa queda pendiente.

## Una vez por coordinador con la tabla antigua

La copia de firma para Windows está en `%USERPROFILE%/.config/esp32-zigbee-ota/signing.pem`. El procedimiento local de recuperación y las huellas públicas de ambas familias están en `%USERPROFILE%/Documents/Codex/shared-infrastructure/Domotica-OTA-access.md`.

La migración necesita acceso serie porque el firmware anterior carece de receptor OTA. Identifica la unidad por su chip y su IEEE de coordinador. Antes de apagarla guarda el estado de la API, incluidos canal, PAN ID, PAN extendido y direcciones IEEE de los dispositivos. Usa una carpeta privada nueva por unidad. Los volcados contienen claves de la red.

Activa ESP-IDF 5.5.3 y compila el chip del coordinador. Comprueba que el bootloader tiene habilitado `CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE`. Guarda el estado de la API antes de intervenir. Selecciona una instancia de ESP Serie y la MAC esperada del inventario. En Windows, sigue el [procedimiento por instancia](../README.md#recuperación-por-usb-en-windows). En macOS o Linux:

```sh
umask 077
copia=$(mktemp -d "$HOME/zigbee-migracion.XXXXXXXX")
curl -fsS "http://$host:8080/api/status" -o "$copia/antes.json"
python tools/serial_install.py --instance "$instancia" --expected-mac "$mac" --build "$build" --backup "$copia/flash.bin"
```

El instalador lee los 4 MiB de la unidad identificada, comprueba el SHA-256 devuelto por la sesión, reconoce el producto y valida la tabla y las escrituras antes de enviar el trabajo. Una copia antigua no acredita la identidad de la placa conectada ahora.

Esta primera carga escribe el bootloader, la tabla, los dos sectores de metadatos OTA y la aplicación en `0x40000`. NVS, PHY, `zb_storage` y `zb_fct` conservan sus direcciones y contenido. Evita el borrado completo y el restablecimiento de fábrica. Una interrupción de esta primera escritura puede requerir repetirla por serie. Una vez conectada la placa por Ethernet, compara `/api/status` con la captura anterior y espera actividad de un dispositivo conocido con la admisión de dispositivos cerrada. Conserva esta evidencia antes de continuar con la primera OTA.

## Actualizaciones mediante la herramienta de línea de comandos

Desde el entorno Python de ESP-IDF se puede consultar el estado, firmar una compilación nueva y enviarla. La firma de publicación queda junto al binario con extensión `.bin.sig`. Los binarios de C5 y C6 se generan en sus respectivos directorios.

```sh
python tools/coordinator_ota.py status "$host"
python tools/coordinator_ota.py sign "$build/esp32_zigbee3.bin"
python tools/coordinator_ota.py upload "$host" "$build/esp32_zigbee3.bin"
```

La orden `upload` pide la contraseña del panel para consultar el inventario Zigbee y vuelve a iniciar sesión si el coordinador reinicia durante la comprobación. Puedes proporcionar la contraseña mediante `ESP32_ZIGBEE_PANEL_PASSWORD` para una ejecución automatizada. `status` y `sign` no requieren esa contraseña. Guarda una copia privada de la clave de firma local `~/.config/esp32-zigbee-ota/signing.pem`. Su clave pública está incluida en `main/ota_public.pem`; la herramienta verifica la correspondencia antes de firmar. Para usar la misma clave desde otro equipo, indica su ruta mediante `--key`. El servicio utiliza HTTP en la LAN. La imagen es visible en tránsito. La placa verifica una firma ECDSA P-256 de la imagen y una segunda firma sobre el desafío de un solo uso y el resumen SHA-256. La clave privada permanece en el equipo de administración.

La herramienta espera la partición nueva, el SHA-256 del ELF exacto y la confirmación de arranque. Comprueba el mismo coordinador, canal, PAN y dispositivos previos. El firmware confirma tras recuperar la red Zigbee original y levantar los servicios Ethernet. Si esa prueba falla o caduca a los 120 segundos vuelve a la versión anterior. Si se corta la transferencia antes de seleccionar la imagen, sigue arrancando la versión actual. Tras un resultado incierto, consulta el estado y la partición antes de reintentar.

## Aceptación en banco por cada chip

1. Con la red restaurada y la admisión cerrada, anota el IEEE y el último informe de un sensor o actuador conocido. Migra la unidad y verifica un nuevo informe de esa misma dirección. Un sensor dormido puede tardar hasta su siguiente despertar.
2. Sube una nueva compilación por Ethernet. Verifica el cambio entre `ota_0` y `ota_1`, el SHA del ELF, el inventario y un informe nuevo del equipo ya emparejado. Repite la actualización en sentido inverso entre particiones.
3. Ensaya la imagen del otro chip, una firma incorrecta, un cuerpo truncado y una desconexión durante la transferencia. Comprueba que la partición en ejecución y la red se conservan.
4. En una unidad de banco interrumpe el primer arranque de prueba antes de la confirmación y comprueba que arranca la versión previa y que el dispositivo conocido vuelve a informar. Para probar el plazo de recuperación, desconecta Ethernet en ese primer arranque y reconecta después del plazo. Registra por separado los resultados de C5 y C6.

## Verificación del 14 de noviembre de 2026

ESP-IDF 5.5.3 compiló y firmamos las dos aplicaciones. La imagen C5 ocupa 1 297 392 B y la C6 ocupa 1 209 248 B. Cada partición de aplicación tiene 1 966 080 B. Se verificaron en ambos artefactos el chip, la huella completa del ELF, la firma, el rechazo de una imagen alterada y la configuración de rollback del bootloader. El comprobador de migración se ensayó con volcados sintéticos de 4 MiB. El protocolo de carga, el desafío firmado y la detección de un dispositivo ausente se probaron con transporte simulado.

Para repetir las comprobaciones después de compilar y firmar ambos destinos, activa ESP-IDF y ejecuta `python tools/test_coordinator_ota.py -v`. En la consulta de solo lectura, el coordinador de la LAN ejecutaba la aplicación anterior en `factory`, en el canal 14, con tres dispositivos registrados. La captura previa está en `logs/hardware/ota/`. Quedan pendientes las pruebas en placa descritas arriba, incluido el informe de un dispositivo ya emparejado después de actualizar.

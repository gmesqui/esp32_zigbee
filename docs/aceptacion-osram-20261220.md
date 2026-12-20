# Aceptación OSRAM · coord-20261220.1

## Resultado

La OSRAM A992 se asoció con la compatibilidad TCLK activa. El coordinador confirmó la autorización y las respuestas de configuración de reporting ON/OFF y nivel. Tras cerrar el join y restaurar TCLK estricto, se apagó y encendió la bombilla. Se observó actividad posterior y permaneció conectada y configurada.

La prueba se realizó en un ESP32-C6 y conservó el canal, el PAN, el PAN extendido, la identidad y el inventario del coordinador. La aceptación cubre esta unidad y un ciclo de alimentación.

## Operación

El modo estricto es el predeterminado. Para una bombilla antigua que no complete TCLK, activa la compatibilidad en **Acciones → Intercambio de clave TCLK** antes de abrir el join. La compatibilidad afecta a toda la red y se conserva tras reiniciar. Reduce la exigencia de intercambio de clave individual durante altas y reconexiones. El cifrado de red permanece activo.

Después de asociar la bombilla, cierra el join. Se puede restaurar TCLK estricto desde el mismo panel. Algunos equipos antiguos podrían necesitar compatibilidad en futuras reconexiones.

## Distribución y seguridad

La aplicación se instala por Ethernet siguiendo la [guía OTA](ota-ethernet.md). El panel, las API y OTA están disponibles sin credenciales en la LAN de desarrollo. Para desplegar este firmware, limita el acceso a una red de confianza mediante controles de red. La comprobación SHA-256 verifica integridad de la imagen y no autentica al remitente.

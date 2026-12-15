# Contrato del coordinador

El panel web solicita crear una contraseña al primer acceso. El coordinador guarda una sal aleatoria y un verificador PBKDF2-HMAC-SHA256 de 30 000 iteraciones en NVS; no conserva la contraseña en claro. Tras iniciar sesión, el navegador recibe una cookie de sesión `HttpOnly` y `SameSite=Strict`. La sesión vive en memoria y se invalida al reiniciar el coordinador. Las páginas, las API de administración y el endpoint de carga OTA del panel requieren una sesión válida.

Homebridge conecta al WebSocket sin contraseña ni token. Las sesiones WebSocket pueden enviar comandos de control, leer inventario y consultar estados. El panel web tiene autenticación separada y no comparte credenciales con Homebridge.

La carga de firmware sigue requiriendo la firma ECDSA de la versión publicada y las comprobaciones de identidad del chip, producto, partición y arranque. La contraseña del panel autentica el acceso a la página OTA; no sustituye la firma del firmware.

El protocolo JSON conserva la versión 1 y las rutas existentes. `hello_ack.data.features` anuncia las capacidades de inventario, estado, comandos, ACK, comandos observados e identificadores de endpoint. Los mensajes `authorize` heredados no son necesarios para operar.

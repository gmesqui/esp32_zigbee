# Homebridge WS Simulator

Aplicacion Flutter para probar el transporte WebSocket del ESP32 sin depender
todavia de Homebridge ni de su plugin.

Valores por defecto:

- Host mDNS: `esp32-zigbee.local`
- URL: `ws://esp32-zigbee.local:8080/ws`
- Protocolo: mensajes JSON con `type`, `msg_id`, `require_ack` y `data`

Uso rapido:

```powershell
cd tools\homebridge_simulator
flutter run -d windows
```

Tambien puede ejecutarse como web:

```powershell
cd tools\homebridge_simulator
flutter run -d web-server --web-hostname 127.0.0.1 --web-port 8088
```

## Acceso al coordinador

Deja vacía la clave para consultar el inventario, recibir eventos o enviar
`hello`, `ping`, `resync` y órdenes de lectura `cmd/get`. Para enviar órdenes
ON/OFF, obtén la clave de operador con `k` en la consola física del coordinador
y pégala en el campo «Clave de operador» antes de conectar.

En escritorio y móvil la clave viaja en la cabecera `Authorization: Bearer`
del WebSocket. El cliente consulta los permisos de esa sesión con `authorize`.
En el navegador la clave viaja en la trama `authorize` de la conexión abierta.
En ambos casos, el simulador habilita los interruptores cuando llega el
`authorize_result` correspondiente con `authorized: true`. Cada reconexión
repite la autorización. Una clave incorrecta, una respuesta ausente o un
coordinador antiguo permiten continuar en modo de lectura.

La clave permanece en memoria mientras la pantalla esté abierta. El campo
de conexión evita incluirla en la URL o el historial de tramas. Con el valor
predeterminado `ws://`, el transporte circula en claro por la LAN de confianza.

En el editor se puede preparar JSON manualmente o desde las plantillas. Durante
un cambio ON/OFF el interruptor conserva el último estado observado. La orden
se confirma con el `cmd_result` del mismo `msg_id`, con `status: "ok"`,
`applied: true` y `confirmed: true`. Los eventos y lecturas actualizan el estado
del dispositivo independientemente de las órdenes pendientes.

## Pruebas en anfitrión

```sh
flutter pub get --enforce-lockfile
flutter analyze --no-pub
flutter test --no-pub
flutter test --no-pub --platform chrome test/widget_test.dart
flutter build web --no-pub
```

El bloqueo de dependencias del repositorio se verifica con Flutter 3.47.9.
Las pruebas usan un WebSocket de bucle local para verificar las cabeceras nativas
y un coordinador simulado para las transiciones de sesión y de estado.

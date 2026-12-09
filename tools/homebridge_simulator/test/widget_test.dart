import 'dart:async';
import 'dart:convert';

import 'package:flutter/material.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:homebridge_simulator/gateway_policy.dart';
import 'package:homebridge_simulator/main.dart';
import 'package:web_socket_channel/web_socket_channel.dart';

class _Socket extends Fake implements WebSocketChannel {
  final incoming = StreamController<String>();
  @override
  final _Sink sink = _Sink();
  @override
  Stream<String> get stream => incoming.stream;
  @override
  Future<void> get ready => Future.value();
  void receive(String type, Map data, {int? replyTo}) {
    incoming.add(jsonEncode({'type': type, 'data': data, 'reply_to': replyTo}));
  }
}

class _Sink extends Fake implements WebSocketSink {
  final sent = <Map<String, dynamic>>[];
  @override
  void add(dynamic value) => sent.add(jsonDecode(value as String));
  @override
  Future<void> close([int? closeCode, String? closeReason]) async {}
}

void main() {
  testWidgets('shows ESP32 WebSocket simulator controls', (tester) async {
    await tester.pumpWidget(const HomebridgeSimulatorApp());

    expect(find.text('Homebridge WS Simulator'), findsOneWidget);
    expect(find.text('esp32-zigbee.local'), findsOneWidget);
    expect(find.text('Conectar'), findsOneWidget);
    expect(find.text('Mensajes WS'), findsOneWidget);
    expect(find.text('Enviar JSON'), findsOneWidget);
    expect(find.text('Dispositivos'), findsOneWidget);
    expect(find.byIcon(Icons.send_outlined), findsOneWidget);
  });

  test(
    'reader allows status requests and rejects manual writes or authorization',
    () {
      final access = GatewayAccess();
      for (final type in ['hello', 'ping', 'resync', 'ack', 'pong']) {
        expect(access.canSend({'type': type}), isTrue);
      }
      expect(
        access.canSend({
          'type': 'cmd',
          'data': {'command': 'get'},
        }),
        isTrue,
      );
      expect(
        access.canSend({
          'type': 'cmd',
          'data': {'command': 'set'},
        }),
        isFalse,
      );
      expect(access.canSend({'type': 'authorize'}), isFalse);
      expect(access.request(8, 'a' * 64, inFrame: false)['data'], isEmpty);
      expect(
        access.accept({
          'type': 'authorize_result',
          'reply_to': 8,
          'data': {'authorized': true},
        }),
        isTrue,
      );
      expect(access.canSend({'type': 'authorize'}), isFalse);
    },
  );

  testWidgets(
    'guest continues reading after timeout and rejects URLs with credentials',
    (tester) async {
      tester.view.physicalSize = const Size(1700, 1000);
      tester.view.devicePixelRatio = 1;
      addTearDown(tester.view.reset);
      final socket = _Socket();
      var connects = 0;
      await tester.pumpWidget(
        MaterialApp(
          home: SimulatorScreen(
            openSocket: (uri, key) {
              connects++;
              return socket;
            },
            tokenInFrame: true,
          ),
        ),
      );
      final hostField = find.widgetWithText(TextField, 'Nombre mDNS');
      final token = 'b' * 64;
      await tester.enterText(
        hostField,
        'ws://esp32-zigbee.local:8080/ws?token=$token',
      );
      await tester.tap(find.text('Conectar'));
      await tester.pump();
      expect(connects, 0);
      for (final text in tester.widgetList<SelectableText>(
        find.byType(SelectableText),
      )) {
        expect(text.data, isNot(contains(token)));
      }
      await tester.enterText(hostField, 'esp32-zigbee.local');
      await tester.enterText(
        find.widgetWithText(TextField, 'Clave de operador (opcional)'),
        token,
      );
      await tester.tap(find.text('Conectar'));
      await tester.pump();
      expect(connects, 1);
      final id = socket.sink.sent.single['msg_id'] as int;
      await tester.pump(const Duration(seconds: 6));
      socket.receive('authorize_result', {'authorized': true}, replyTo: id);
      await tester.pump();
      expect(find.text('Modo de lectura'), findsOneWidget);
      await tester.tap(find.text('ON'));
      await tester.pump();
      await tester.tap(find.byIcon(Icons.send_outlined));
      await tester.pump();
      expect(socket.sink.sent, hasLength(1));
      await tester.tap(find.text('resync'));
      await tester.pump();
      await tester.tap(find.byIcon(Icons.send_outlined));
      await tester.pump();
      expect(socket.sink.sent.last['type'], 'resync');
      await socket.incoming.close();
      await tester.pumpAndSettle();
    },
  );

  testWidgets(
    'browser authorizes each connection and waits for observed state',
    (tester) async {
      tester.view.physicalSize = const Size(1700, 1000);
      tester.view.devicePixelRatio = 1;
      addTearDown(tester.view.reset);
      final sockets = <_Socket>[];
      final token = 'a' * 64;
      await tester.pumpWidget(
        MaterialApp(
          home: SimulatorScreen(
            openSocket: (uri, key) {
              expect(uri.toString(), 'ws://esp32-zigbee.local:8080/ws');
              expect(key, token);
              final socket = _Socket();
              sockets.add(socket);
              return socket;
            },
            tokenInFrame: true,
          ),
        ),
      );
      final keyField = find.widgetWithText(
        TextField,
        'Clave de operador (opcional)',
      );
      expect(tester.widget<TextField>(keyField).obscureText, isTrue);
      await tester.enterText(keyField, token);
      await tester.tap(find.text('Conectar'));
      await tester.pump();
      final first = sockets.single;
      final request = first.sink.sent.single;
      expect(request['type'], 'authorize');
      expect(request['data'], {'token': token});
      final id = request['msg_id'] as int;
      expect(find.text('Modo de lectura'), findsOneWidget);

      first.receive('inventory_chunk', {
        'stream_id': 'i-1',
        'generation': 1,
        'index': 0,
        'final': true,
        'devices': [
          {
            'device_id': 'lamp',
            'capabilities': ['switch'],
          },
        ],
      });
      first.receive('authorize_result', {'authorized': true}, replyTo: id + 3);
      await tester.pump();
      Switch deviceSwitch() => tester.widget<Switch>(find.byType(Switch));
      expect(deviceSwitch().onChanged, isNull);
      first.receive('authorize_result', {'authorized': true}, replyTo: id);
      await tester.pump();
      expect(find.text('Acceso de operador'), findsOneWidget);
      expect(deviceSwitch().onChanged, isNotNull);
      await tester.tap(find.byType(Switch));
      await tester.pump();
      final cmdId = first.sink.sent.last['msg_id'] as int;
      expect(first.sink.sent.last['type'], 'cmd');
      expect(deviceSwitch().value, isFalse);
      first.receive('ack', {}, replyTo: cmdId);
      await tester.pump();
      expect(deviceSwitch().onChanged, isNull);
      first.receive('cmd_result', {
        'status': 'ok',
        'applied': true,
      }, replyTo: cmdId);
      await tester.pump();
      expect(deviceSwitch().value, isFalse);
      await tester.tap(find.byType(Switch));
      await tester.pump();
      final secondId = first.sink.sent.last['msg_id'] as int;
      first.receive('cmd_result', {
        'status': 'ok',
        'applied': true,
        'confirmed': true,
      }, replyTo: cmdId);
      await tester.pump();
      expect(deviceSwitch().value, isFalse);
      first.receive('cmd_result', {
        'status': 'ok',
        'applied': true,
        'confirmed': true,
      }, replyTo: secondId);
      await tester.pump();
      expect(deviceSwitch().value, isTrue);
      first.receive('error', {'detail': token});
      await tester.pumpAndSettle();
      for (final text in tester.widgetList<SelectableText>(
        find.byType(SelectableText),
      )) {
        expect(text.data, isNot(contains(token)));
      }
      await first.incoming.close();
      await tester.pump();
      await tester.tap(find.text('Conectar'));
      await tester.pump();
      final second = sockets.last;
      final newId = second.sink.sent.single['msg_id'] as int;
      expect(newId, isNot(id));
      expect(find.text('Modo de lectura'), findsOneWidget);
      second.receive('authorize_result', {'authorized': true}, replyTo: id);
      second.receive('authorize_result', {'authorized': false}, replyTo: newId);
      await tester.pump();
      expect(find.text('Modo de lectura'), findsOneWidget);
      expect(find.text('Acceso de operador'), findsNothing);
      await second.incoming.close();
      await tester.pumpAndSettle();
    },
  );
}

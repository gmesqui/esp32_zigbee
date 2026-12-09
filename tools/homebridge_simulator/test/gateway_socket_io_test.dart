@TestOn('vm')
library;

import 'dart:io';

import 'package:flutter_test/flutter_test.dart';
import 'package:homebridge_simulator/gateway_socket_io.dart';

void main() {
  test('native sockets put the key only in the handshake header', () async {
    final server = await HttpServer.bind(InternetAddress.loopbackIPv4, 0);
    addTearDown(() => server.close(force: true));
    final headers = <String?>[];
    final requests = <Uri>[];
    server.listen((request) async {
      headers.add(request.headers.value(HttpHeaders.authorizationHeader));
      requests.add(request.uri);
      final socket = await WebSocketTransformer.upgrade(request);
      socket.listen(socket.add);
    });
    final uri = Uri.parse('ws://127.0.0.1:${server.port}/ws');
    final token = 'a' * 64;
    for (final credential in ['', token]) {
      final channel = openGatewaySocket(uri, credential);
      await channel.ready;
      channel.sink.add('ping');
      expect(await channel.stream.first, 'ping');
      await channel.sink.close();
    }
    expect(headers, [null, 'Bearer $token']);
    expect(requests.map((uri) => uri.toString()), ['/ws', '/ws']);
    expect(sendsTokenInFrame, isFalse);
  });
}

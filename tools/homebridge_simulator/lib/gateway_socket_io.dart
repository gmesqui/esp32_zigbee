import 'package:web_socket_channel/io.dart';
import 'package:web_socket_channel/web_socket_channel.dart';

const sendsTokenInFrame = false;

WebSocketChannel openGatewaySocket(Uri uri, String token) =>
    IOWebSocketChannel.connect(
      uri,
      headers: token.isEmpty ? null : {'Authorization': 'Bearer $token'},
      connectTimeout: const Duration(seconds: 5),
    );

import 'package:web_socket_channel/web_socket_channel.dart';

const sendsTokenInFrame = true;

WebSocketChannel openGatewaySocket(Uri uri, String token) =>
    WebSocketChannel.connect(uri);

class GatewayAccess {
  int? _requestId;
  bool authorized = false;

  Map<String, dynamic> request(
    int msgId,
    String token, {
    required bool inFrame,
  }) {
    reset();
    _requestId = msgId;
    return {
      'type': 'authorize',
      'msg_id': msgId,
      'require_ack': false,
      'data': {if (inFrame) 'token': token},
    };
  }

  bool accept(Map<String, dynamic> message) {
    if (_requestId == null ||
        message['type'] != 'authorize_result' ||
        message['reply_to'] is! int ||
        message['reply_to'] != _requestId) {
      return false;
    }
    _requestId = null;
    final data = message['data'];
    authorized = data is Map && data['authorized'] == true;
    return true;
  }

  void reset() {
    _requestId = null;
    authorized = false;
  }

  bool canSend(Object? message) {
    if (message is! Map || message['type'] == 'authorize') return false;
    if (authorized) return true;
    return switch (message) {
      {'type': 'cmd', 'data': {'command': 'get'}} => true,
      {'type': 'hello' || 'ping' || 'pong' || 'ack' || 'resync' || 'error'} =>
        true,
      _ => false,
    };
  }
}

bool confirmsCommand(Map<String, dynamic> data) =>
    data['status'] == 'ok' &&
    data['applied'] == true &&
    data['confirmed'] == true;

bool validOperatorToken(String value) =>
    RegExp(r'^[0-9a-f]{64}$').hasMatch(value);

String redactGatewayLog(String text, String token) {
  if (token.isEmpty) return text;
  return text.replaceAll(token, '[oculto]');
}

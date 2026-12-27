# Additional Protocols (WebSocket, MQTT, gRPC)

Beyond HTTP/REST, GraphQL, and SSE, API Tester includes native clients for **WebSocket / Socket.IO**, **MQTT 3.1.1 / 5.0**, and **gRPC / Protobuf** with zero extra runtime dependencies.

## WebSocket / Socket.IO (`Ctrl+Shift+T`)

Open via **File > New WebSocket Tab** or the left navigation rail (`WS`).

Features:
- Connects to `ws://` and `wss://` endpoints using `Qt6WebSockets`.
- Custom handshake headers support.
- Saved message templates for rapid testing.
- Ping/Pong latency RTT badge.
- Timestamped, color-coded incoming/outgoing message log with JSON formatting and filtering.
- Clean disconnect on tab close and application exit.

## MQTT 3.1.1 / 5.0

Open via **File > New MQTT Tab**.

Implemented natively in `src/core/mqtt_client.cpp` directly over `QTcpSocket` / `QSslSocket` without external MQTT DLLs.

### Connection Options
- **Host & Port:** Defaults to `127.0.0.1:1883` (`8883` automatically when TLS is toggled on).
- **Protocol Version:** `MQTT 3.1.1` (level 4) or `MQTT 5.0` (level 5 with property-length framing).
- **TLS:** Optional encrypted transport via `QSslSocket`.
- **Client ID:** Custom or auto-generated (`apitester-<id>`).
- **Credentials:** Optional username and password.
- **Keep-Alive:** Sends `PINGREQ` automatically every keep-alive interval (default 30 s) and handles `PINGRESP`.

### Messaging Features
- **Subscriptions:** Subscribe with topic wildcards (`+`, `#`) and QoS `0`, `1`, or `2`; unsubscribe any active topic.
- **Publishing:** Publish text/JSON payloads with QoS `0`, `1`, or `2` and **Retain** flag.
- **Acknowledgements:** Sends `PUBACK` for incoming QoS 1 messages and `PUBREC` / `PUBCOMP` for QoS 2 flows.
- **Live Log:** Direction badges (`PUB` / `SUB`), QoS, retained flag, timestamps, payload text filter, and Clear button.

## gRPC / Protobuf

Open via **File > New gRPC Tab**.

Implemented natively in `src/core/grpc_client.cpp` using a built-in `.proto` parser, Protobuf binary wire codec, 5-byte gRPC message framing, and HTTP/2 transport via libcurl (`h2c` prior knowledge for `http://`, ALPN HTTP/2 TLS for `https://`). No heavy `grpc`/`protobuf` runtime DLLs are added to the installer.

### Capabilities
- **`.proto` Parser:** Load a `.proto` file or paste definitions directly; parses `syntax`, `package`, `message` (scalar, `repeated`, nested message references, field numbers), `service`, and `rpc` definitions.
- **Sample Payload Generator:** Automatically generates starter JSON for the selected RPC's input message.
- **Protobuf Wire Codec:** Converts JSON to/from binary Protobuf wire format (`varint`, `zigzag` for `sint32`/`sint64`, `bool`, `string`, `bytes` base64, `float`, `double`, `fixed32`/`sfixed32`, `fixed64`/`sfixed64`, nested messages, and `repeated` arrays).
- **Unary RPC Invocation:** Sends 5-byte length-prefixed gRPC frame with `Content-Type: application/grpc`, `TE: trailers`, and custom metadata headers.
- **Response Inspection:** Displays `grpc-status`, `grpc-message`, HTTP status, elapsed time, decoded JSON output (or hex fallback if no output message type is mapped).
- **Server Reflection:** Click **Reflect** to query `grpc.reflection.v1alpha.ServerReflection/ServerReflectionInfo` and list exposed services when enabled on the server.

### Current Scope Notes
- Unary gRPC RPCs and server reflection service listing are supported. Client/server/bidirectional streaming RPCs and compiled `google.protobuf` well-known descriptors are not yet included in the zero-bloat native codec.
- The `.proto` parser targets common proto2/proto3 message and service blocks; complex `oneof` or `map<K,V>` extensions should be represented with explicit fields if needed.

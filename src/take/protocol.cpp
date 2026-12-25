#include "take/protocol.h"

#include <QJsonArray>
#include <QJsonValue>
#include <QRandomGenerator>

#include <cstring>

namespace Kivi {

namespace {

void appendBe16(QByteArray &out, quint16 value) {
    out.append(static_cast<char>((value >> 8) & 0xff));
    out.append(static_cast<char>(value & 0xff));
}

void appendBe32(QByteArray &out, quint32 value) {
    out.append(static_cast<char>((value >> 24) & 0xff));
    out.append(static_cast<char>((value >> 16) & 0xff));
    out.append(static_cast<char>((value >> 8) & 0xff));
    out.append(static_cast<char>(value & 0xff));
}

void appendBe64(QByteArray &out, quint64 value) {
    for (int shift = 56; shift >= 0; shift -= 8)
        out.append(static_cast<char>((value >> shift) & 0xff));
}

QString stringValue(const QJsonObject &object, const char *key) {
    const QJsonValue value = object.value(QLatin1String(key));
    return value.isString() ? value.toString() : QString();
}

qint64 integerValue(const QJsonObject &object, const char *key, bool *present = nullptr) {
    const QJsonValue value = object.value(QLatin1String(key));
    if (present)
        *present = value.isDouble();
    return value.isDouble() ? static_cast<qint64>(value.toDouble()) : 0;
}

double doubleValue(const QJsonObject &object, const char *key) {
    const QJsonValue value = object.value(QLatin1String(key));
    return value.isDouble() ? value.toDouble() : 0.0;
}

bool boolValue(const QJsonObject &object, const char *key, bool fallback = false) {
    const QJsonValue value = object.value(QLatin1String(key));
    return value.isBool() ? value.toBool() : fallback;
}

} // namespace

QString randomHex(int bytes) {
    static const char digits[] = "0123456789abcdef";
    QString out;
    out.reserve(bytes * 2);
    while (out.size() < bytes * 2) {
        const quint64 value = QRandomGenerator::system()->generate64();
        for (int i = 0; i < 8 && out.size() < bytes * 2; ++i) {
            const quint8 byte = static_cast<quint8>((value >> (i * 8)) & 0xff);
            out.append(QLatin1Char(digits[byte >> 4]));
            out.append(QLatin1Char(digits[byte & 0x0f]));
        }
    }
    return out;
}

QString traceparentFor(const QString &traceId) {
    return QStringLiteral("00-%1-%2-01").arg(traceId, randomHex(8));
}

AddressedTake::AddressedTake(const QUuid &takeId)
    : m_takeId(takeId), m_hash(QCryptographicHash::Sha256) {}

QString AddressedTake::takeIdText() const {
    return m_takeId.toString(QUuid::WithoutBraces).toLower();
}

quint32 AddressedTake::nextSocketGeneration() {
    return ++m_generations;
}

QList<AddressedTake::Chunk> AddressedTake::append(const QByteArray &capture) {
    QList<Chunk> chunks;
    if (m_finished || capture.isEmpty())
        return chunks;
    m_partial.append(capture);
    const qsizetype wholeFrames = m_partial.size() / kFrameBytes;
    if (wholeFrames == 0)
        return chunks;
    Chunk chunk;
    chunk.firstSequence = static_cast<quint64>(m_nextSequence);
    chunk.pcm = m_partial.left(wholeFrames * kFrameBytes);
    m_partial.remove(0, wholeFrames * kFrameBytes);
    m_hash.addData(chunk.pcm);
    m_pcm.append(chunk.pcm);
    m_nextSequence += wholeFrames;
    chunks.append(chunk);
    return chunks;
}

QList<AddressedTake::Chunk> AddressedTake::finish() {
    QList<Chunk> chunks;
    if (m_finished)
        return chunks;
    if (!m_partial.isEmpty() || m_nextSequence == 0) {
        QByteArray frame(kFrameBytes, '\0');
        if (!m_partial.isEmpty())
            std::memcpy(frame.data(), m_partial.constData(), static_cast<size_t>(m_partial.size()));
        m_partial.clear();
        Chunk chunk;
        chunk.firstSequence = static_cast<quint64>(m_nextSequence);
        chunk.pcm = frame;
        m_hash.addData(frame);
        m_pcm.append(frame);
        ++m_nextSequence;
        chunks.append(chunk);
    }
    m_digest = m_hash.result().toHex();
    m_finished = true;
    return chunks;
}

QList<AddressedTake::Chunk> AddressedTake::replayChunks(qint64 fromFrame) const {
    QList<Chunk> chunks;
    if (fromFrame < 0)
        fromFrame = 0;
    const qint64 totalFrames = m_pcm.size() / kFrameBytes;
    if (fromFrame >= totalFrames)
        return chunks;
    Chunk chunk;
    chunk.firstSequence = static_cast<quint64>(fromFrame);
    chunk.pcm = m_pcm.mid(static_cast<qsizetype>(fromFrame * kFrameBytes));
    chunks.append(chunk);
    return chunks;
}

QJsonObject AddressedTake::manifest(quint32 generation) const {
    return QJsonObject{
        {QStringLiteral("socket_generation"), static_cast<qint64>(generation)},
        {QStringLiteral("final_frame_sequence"), static_cast<qint64>(m_nextSequence - 1)},
        {QStringLiteral("frame_count"), static_cast<qint64>(m_nextSequence)},
        {QStringLiteral("pcm_byte_count"), static_cast<qint64>(m_nextSequence * kFrameBytes)},
        {QStringLiteral("sample_rate_hz"), kSampleRate},
        {QStringLiteral("channels"), 1},
        {QStringLiteral("bits_per_sample"), 16},
        {QStringLiteral("pcm_sha256"), QString::fromLatin1(m_digest)},
    };
}

QByteArray buildKaf1Packet(const QUuid &takeId, quint32 generation, quint64 firstSequence, const QByteArray &pcm) {
    const int frames = static_cast<int>(pcm.size() / kFrameBytes);
    QByteArray packet;
    packet.reserve(34 + pcm.size());
    packet.append("KAF1", 4);
    packet.append(takeId.toRfc4122());
    appendBe32(packet, generation);
    appendBe64(packet, firstSequence);
    appendBe16(packet, static_cast<quint16>(qBound(0, frames, kMaxFramesPerPacket)));
    packet.append(pcm);
    return packet;
}

QList<QByteArray> buildKaf1Packets(const QUuid &takeId, quint32 generation, quint64 firstSequence,
                                   const QByteArray &pcm) {
    QList<QByteArray> packets;
    if (pcm.isEmpty() || pcm.size() % kFrameBytes != 0)
        return packets;
    const int totalFrames = static_cast<int>(pcm.size() / kFrameBytes);
    for (int offset = 0; offset < totalFrames; offset += kMaxFramesPerPacket) {
        const int frames = qMin(kMaxFramesPerPacket, totalFrames - offset);
        packets.append(buildKaf1Packet(takeId, generation, firstSequence + static_cast<quint64>(offset),
                                       pcm.mid(offset * kFrameBytes, frames * kFrameBytes)));
    }
    return packets;
}

QJsonObject buildContextJson(const ContextInfo &info) {
    QJsonObject capabilities{{QStringLiteral("spoken_shortcuts_v1"), true}};
    QJsonObject object{
        {QStringLiteral("type"), QStringLiteral("context")},
        {QStringLiteral("transcription_mode"), info.transcriptionMode},
        {QStringLiteral("formatting_enabled"), info.formattingEnabled},
        {QStringLiteral("session_id"), info.sessionId},
        {QStringLiteral("auto_persona_resolution"), true},
        {QStringLiteral("client_capabilities"), capabilities},
        {QStringLiteral("supports_formatting_progress"), true},
        {QStringLiteral("incognito"), info.incognito},
    };
    if (!info.languageHint.isEmpty())
        object.insert(QStringLiteral("language_hint"), info.languageHint);
    if (!info.clientTakeId.isEmpty())
        object.insert(QStringLiteral("client_take_id"), info.clientTakeId);
    if (!info.traceId.isEmpty()) {
        object.insert(QStringLiteral("trace_id"), info.traceId);
        object.insert(QStringLiteral("traceparent"),
                      info.traceparent.isEmpty() ? traceparentFor(info.traceId) : info.traceparent);
    }
    const bool unknownWindow = info.appName.isEmpty() && info.appClass.isEmpty() && info.windowTitle.isEmpty();
    const QString appName = unknownWindow ? QStringLiteral("Kivi") : info.appName;
    const QString appClass = unknownWindow ? QStringLiteral("kivi") : info.appClass;
    QJsonObject app;
    if (!appName.isEmpty()) {
        object.insert(QStringLiteral("frontmost_app"), appName);
        app.insert(QStringLiteral("app_name"), appName);
    }
    if (!appClass.isEmpty())
        app.insert(QStringLiteral("bundle_id"), appClass);
    if (!info.windowTitle.isEmpty())
        app.insert(QStringLiteral("window_title"), info.windowTitle);
    object.insert(QStringLiteral("app_context"), app);
    if (!info.stylePreset.isEmpty())
        object.insert(QStringLiteral("general_app_style_preset"), info.stylePreset);
    if (info.idleTimeoutSecs > 0)
        object.insert(QStringLiteral("idle_timeout_secs"), info.idleTimeoutSecs);
    if (info.addressed) {
        capabilities.insert(QStringLiteral("addressed_pcm_v1"), true);
        object.insert(QStringLiteral("client_capabilities"), capabilities);
        object.insert(QStringLiteral("audio_protocol"), QStringLiteral("addressed_pcm_v1"));
        object.insert(QStringLiteral("socket_generation"), static_cast<qint64>(info.socketGeneration));
    }
    return object;
}

QJsonObject buildEndOfSpeechJson(const QString &traceId, const QString &stylePreset, const QString &languageHint,
                                 const QJsonObject &audioManifest, bool hasManifest,
                                 const ScreenContext &screenContext) {
    QJsonObject object{
        {QStringLiteral("type"), QStringLiteral("end_of_speech")},
        {QStringLiteral("evidence_capture_enabled"), false},
    };
    if (!traceId.isEmpty())
        object.insert(QStringLiteral("trace_id"), traceId);
    if (!stylePreset.isEmpty())
        object.insert(QStringLiteral("general_app_style_preset"), stylePreset);
    if (!languageHint.isEmpty())
        object.insert(QStringLiteral("language_hint"), languageHint);
    if (hasManifest)
        object.insert(QStringLiteral("audio_manifest"), audioManifest);
    const QJsonObject context = screenContextJson(screenContext);
    for (auto it = context.begin(); it != context.end(); ++it)
        object.insert(it.key(), it.value());
    return object;
}

ServerMessage parseServerMessage(const QJsonObject &object) {
    ServerMessage message;
    message.rawType = stringValue(object, "type");
    if (message.rawType == QLatin1String("ack")) {
        message.kind = ServerMessage::Kind::Ack;
        message.sessionId = stringValue(object, "session_id");
        const QJsonArray protocols = object.value(QStringLiteral("audio_protocols")).toArray();
        for (const QJsonValue &value : protocols) {
            if (value.isString())
                message.audioProtocols.append(value.toString());
        }
    } else if (message.rawType == QLatin1String("ready")) {
        message.kind = ServerMessage::Kind::Ready;
        message.sessionId = stringValue(object, "session_id");
        message.audioProtocol = stringValue(object, "audio_protocol");
        message.socketGeneration = static_cast<quint32>(integerValue(object, "socket_generation"));
        message.hasSocketGeneration = object.value(QStringLiteral("socket_generation")).isDouble();
        message.replayFromSequence = integerValue(object, "replay_from_sequence");
    } else if (message.rawType == QLatin1String("audio_ack") || message.rawType == QLatin1String("audio_incomplete")) {
        message.kind = message.rawType == QLatin1String("audio_ack") ? ServerMessage::Kind::AudioAck
                                                                    : ServerMessage::Kind::AudioIncomplete;
        message.socketGeneration = static_cast<quint32>(integerValue(object, "socket_generation"));
        message.highestContiguousSequence = integerValue(object, "highest_contiguous_sequence");
        message.acceptedFrameCount = integerValue(object, "accepted_frame_count");
        const QJsonArray ranges = object.value(QStringLiteral("missing_ranges")).toArray();
        for (const QJsonValue &value : ranges) {
            const QJsonObject range = value.toObject();
            const QJsonValue first = range.value(QStringLiteral("first"));
            const QJsonValue last = range.value(QStringLiteral("last"));
            if (first.isDouble() && last.isDouble() && last.toDouble() >= first.toDouble()
                && first.toDouble() >= 0.0)
                message.missingRanges.append(qMakePair(static_cast<qint64>(first.toDouble()),
                                                       static_cast<qint64>(last.toDouble())));
        }
    } else if (message.rawType == QLatin1String("audio_complete")) {
        message.kind = ServerMessage::Kind::AudioComplete;
        message.socketGeneration = static_cast<quint32>(integerValue(object, "socket_generation"));
        message.frameCount = integerValue(object, "frame_count");
        message.pcmSha256 = stringValue(object, "pcm_sha256").trimmed();
        message.hasPcmSha256 = !message.pcmSha256.isEmpty();
    } else if (message.rawType == QLatin1String("speech_start")) {
        message.kind = ServerMessage::Kind::SpeechStart;
    } else if (message.rawType == QLatin1String("interim")) {
        message.kind = ServerMessage::Kind::Interim;
        message.segmentIdx = static_cast<int>(integerValue(object, "segment_idx"));
        message.text = stringValue(object, "text");
        message.isFinal = object.value(QStringLiteral("is_final")).toBool(true);
        message.ok = !object.contains(QStringLiteral("is_final")) || message.isFinal;
        message.hasOk = true;
    } else if (message.rawType == QLatin1String("route_hint")) {
        message.kind = ServerMessage::Kind::RouteHint;
        message.route = stringValue(object, "route");
        message.rawTranscript = stringValue(object, "raw_transcript");
    } else if (message.rawType == QLatin1String("eos_ack")) {
        message.kind = ServerMessage::Kind::EosAck;
        message.rawWords = integerValue(object, "raw_words");
        message.expectedFormatMs = doubleValue(object, "expected_format_ms");
    } else if (message.rawType == QLatin1String("formatting_progress")) {
        message.kind = ServerMessage::Kind::FormattingProgress;
        message.elapsedMs = doubleValue(object, "elapsed_ms");
        message.expectedFormatMs = doubleValue(object, "expected_format_ms");
    } else if (message.rawType == QLatin1String("final")) {
        message.kind = ServerMessage::Kind::Final;
        message.formattedText = stringValue(object, "formatted_text");
        message.rawTranscript = stringValue(object, "raw_transcript");
        message.detectedLanguage = stringValue(object, "detected_language");
        message.route = stringValue(object, "route");
        message.resolvedPersona = stringValue(object, "resolved_persona");
        message.resolvedPreset = stringValue(object, "resolved_preset");
        message.contentKind = stringValue(object, "content_kind");
        const QJsonObject metadata = object.value(QStringLiteral("metadata")).toObject();
        const QJsonObject formattingMeta = object.value(QStringLiteral("formatting_meta")).toObject();
        const QJsonValue rootOutput = object.value(QStringLiteral("output_suspect"));
        const QJsonValue rootFormat = object.value(QStringLiteral("formatting_degraded"));
        message.rootOutputSuspectPresent = rootOutput.isBool();
        message.rootOutputSuspectValue = rootOutput.isBool() && rootOutput.toBool();
        message.rootFormattingDegradedPresent = rootFormat.isBool();
        message.rootFormattingDegradedValue = rootFormat.isBool() && rootFormat.toBool();
        const bool metadataFormatting =
            boolValue(metadata, "formatting_degraded")
            || boolValue(metadata, "raw_ladder_exhausted")
            || doubleValue(metadata, "formatting_degraded_slices") > 0.0
            || boolValue(formattingMeta, "formatting_degraded");
        const bool formattingDegraded =
            message.rootFormattingDegradedValue || metadataFormatting
            || doubleValue(object, "formatting_degraded_slices") > 0.0;
        message.formattingDegraded = formattingDegraded;
        message.outputSuspect = formattingDegraded || message.rootOutputSuspectValue
                               || boolValue(metadata, "output_suspect")
                               || boolValue(formattingMeta, "output_suspect");
        message.serverDurable = boolValue(object, "server_durable");
        message.clientTakeId = stringValue(metadata, "client_take_id");
        const QJsonArray segments = object.value(QStringLiteral("raw_segments")).toArray();
        for (const QJsonValue &segment : segments) {
            if (segment.isString())
                message.rawSegments.append(segment.toString());
            else if (segment.isObject())
                message.rawSegments.append(segment.toObject().value(QStringLiteral("text")).toString());
        }
    } else if (message.rawType == QLatin1String("edit_final")) {
        message.kind = ServerMessage::Kind::EditFinal;
        message.text = stringValue(object, "text");
        message.rawTranscript = stringValue(object, "edit_request_text");
        message.resolvedPersona = stringValue(object, "resolved_persona_slug");
    } else if (message.rawType == QLatin1String("error")) {
        message.kind = ServerMessage::Kind::Error;
        message.errorCode = stringValue(object, "code");
        if (message.errorCode.isEmpty())
            message.errorCode = QStringLiteral("ERROR");
        message.errorMessage = stringValue(object, "message");
    } else if (message.rawType == QLatin1String("pong")) {
        message.kind = ServerMessage::Kind::Pong;
    } else if (message.rawType == QLatin1String("auth_refresh_ack")) {
        message.kind = ServerMessage::Kind::AuthRefreshAck;
        message.ok = boolValue(object, "ok");
        message.hasOk = object.value(QStringLiteral("ok")).isBool();
    }
    return message;
}

} // namespace Kivi

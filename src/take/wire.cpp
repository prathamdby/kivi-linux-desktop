#include "take/wire.h"

#include <QJsonArray>
#include <QRandomGenerator>
#include <QtEndian>

using namespace Qt::StringLiterals;

namespace kivi::take {

namespace {

template <typename Number>
void appendBigEndian(QByteArray &out, Number value) {
    const Number swapped = qToBigEndian(value);
    out.append(reinterpret_cast<const char *>(&swapped), sizeof(swapped));
}

qint64 integer(const QJsonObject &object, QLatin1StringView key) {
    return static_cast<qint64>(object.value(key).toDouble());
}

bool isTrue(const QJsonObject &object, QLatin1StringView key) {
    return object.value(key).toBool();
}

void insertText(QJsonObject &object, QLatin1StringView key, const QString &value) {
    if (!value.isEmpty())
        object.insert(key, value);
}

ServerMessage::Kind kindOf(const QString &type) {
    using Kind = ServerMessage::Kind;
    static const QHash<QString, Kind> kinds{
        {u"ack"_s, Kind::Ack},
        {u"ready"_s, Kind::Ready},
        {u"audio_ack"_s, Kind::AudioAck},
        {u"audio_incomplete"_s, Kind::AudioIncomplete},
        {u"audio_complete"_s, Kind::AudioComplete},
        {u"interim"_s, Kind::Interim},
        {u"eos_ack"_s, Kind::FormattingProgress},
        {u"formatting_progress"_s, Kind::FormattingProgress},
        {u"final"_s, Kind::Final},
        {u"error"_s, Kind::Error},
        {u"pong"_s, Kind::Pong},
        {u"auth_refresh_ack"_s, Kind::AuthRefreshAck},
    };
    return kinds.value(type, Kind::Other);
}

QList<FrameRange> missingRanges(const QJsonObject &object) {
    QList<FrameRange> ranges;
    for (const QJsonValue &value : object.value("missing_ranges"_L1).toArray()) {
        const QJsonValue first = value["first"_L1];
        const QJsonValue last = value["last"_L1];
        if (!first.isDouble() || !last.isDouble() || first.toDouble() < 0 || last.toDouble() < first.toDouble())
            continue;
        const auto start = static_cast<qint64>(first.toDouble());
        ranges.append({start, static_cast<qint64>(last.toDouble()) - start + 1});
    }
    return ranges;
}

void readFinal(const QJsonObject &object, ServerMessage &message) {
    const QJsonObject metadata = object.value("metadata"_L1).toObject();
    const QJsonObject formatting = object.value("formatting_meta"_L1).toObject();
    message.formattedText = object.value("formatted_text"_L1).toString();
    message.rawTranscript = object.value("raw_transcript"_L1).toString();
    message.resolvedPersona = object.value("resolved_persona"_L1).toString();
    message.resolvedPreset = object.value("resolved_preset"_L1).toString();
    message.clientTakeId = metadata.value("client_take_id"_L1).toString();
    for (const QJsonValue &segment : object.value("raw_segments"_L1).toArray()) {
        if (segment.isString())
            message.rawSegments.append(segment.toString());
        else if (segment.isObject())
            message.rawSegments.append(segment["text"_L1].toString());
    }
    message.formattingDegraded = isTrue(object, "formatting_degraded"_L1)
                                 || object.value("formatting_degraded_slices"_L1).toDouble() > 0
                                 || isTrue(metadata, "formatting_degraded"_L1)
                                 || isTrue(metadata, "raw_ladder_exhausted"_L1)
                                 || metadata.value("formatting_degraded_slices"_L1).toDouble() > 0
                                 || isTrue(formatting, "formatting_degraded"_L1);
    message.outputSuspect = message.formattingDegraded || isTrue(object, "output_suspect"_L1)
                            || isTrue(metadata, "output_suspect"_L1) || isTrue(formatting, "output_suspect"_L1);
    message.declaredClean = !message.outputSuspect && declaredClean(object);
}

} // namespace

QString idText(const QUuid &id) {
    return id.toString(QUuid::WithoutBraces).toLower();
}

QString randomHex(int bytes) {
    QByteArray random(bytes, Qt::Uninitialized);
    for (char &byte : random)
        byte = static_cast<char>(QRandomGenerator::system()->bounded(256));
    return QString::fromLatin1(random.toHex());
}

QString traceparentFor(const QString &traceId) {
    return u"00-%1-%2-01"_s.arg(traceId, randomHex(8));
}

FrameRange TakeAudio::take(const QByteArray &frames) {
    const FrameRange range{frameCount(), frames.size() / kFrameBytes};
    m_hash.addData(frames);
    m_pcm.append(frames);
    return range;
}

FrameRange TakeAudio::append(const QByteArray &capture) {
    if (m_finished)
        return {frameCount(), 0};
    m_partialFrame.append(capture);
    const qsizetype whole = m_partialFrame.size() / kFrameBytes * kFrameBytes;
    const FrameRange range = take(m_partialFrame.left(whole));
    m_partialFrame.remove(0, whole);
    return range;
}

FrameRange TakeAudio::finish() {
    FrameRange range{frameCount(), 0};
    if (m_finished)
        return range;
    if (!m_partialFrame.isEmpty() || m_pcm.isEmpty())
        range = take(m_partialFrame.leftJustified(kFrameBytes, '\0'));
    m_partialFrame.clear();
    m_sha256 = m_hash.result().toHex();
    m_finished = true;
    return range;
}

QByteArray TakeAudio::pcm(FrameRange range) const {
    return m_pcm.mid(range.first * kFrameBytes, range.count * kFrameBytes);
}

QJsonObject TakeAudio::manifest(quint32 socketGeneration) const {
    return {
        {"socket_generation"_L1, static_cast<qint64>(socketGeneration)},
        {"final_frame_sequence"_L1, frameCount() - 1},
        {"frame_count"_L1, frameCount()},
        {"pcm_byte_count"_L1, static_cast<qint64>(m_pcm.size())},
        {"sample_rate_hz"_L1, kSampleRate},
        {"channels"_L1, 1},
        {"bits_per_sample"_L1, 16},
        {"pcm_sha256"_L1, QString::fromLatin1(m_sha256)},
    };
}

QList<QByteArray> audioPackets(const QUuid &takeId, quint32 socketGeneration, qint64 firstFrame,
                               const QByteArray &pcm) {
    QList<QByteArray> packets;
    if (pcm.size() % kFrameBytes != 0)
        return packets;
    const qint64 total = pcm.size() / kFrameBytes;
    for (qint64 offset = 0; offset < total; offset += kMaxFramesPerPacket) {
        const qint64 frames = qMin<qint64>(kMaxFramesPerPacket, total - offset);
        QByteArray packet("KAF1");
        packet.append(takeId.toRfc4122());
        appendBigEndian<quint32>(packet, socketGeneration);
        appendBigEndian<quint64>(packet, static_cast<quint64>(firstFrame + offset));
        appendBigEndian<quint16>(packet, static_cast<quint16>(frames));
        packet.append(pcm.mid(offset * kFrameBytes, frames * kFrameBytes));
        packets.append(packet);
    }
    return packets;
}

QJsonObject contextMessage(const ContextInfo &info) {
    QJsonObject message{
        {"type"_L1, "context"_L1},
        {"transcription_mode"_L1, "codemix"_L1},
        {"formatting_enabled"_L1, info.formatting},
        {"session_id"_L1, info.sessionId},
        {"auto_persona_resolution"_L1, true},
        {"client_capabilities"_L1, QJsonObject{{"spoken_shortcuts_v1"_L1, true}, {QLatin1StringView(kAudioProtocol), true}}},
        {"supports_formatting_progress"_L1, true},
        {"incognito"_L1, info.incognito},
        {"audio_protocol"_L1, QLatin1StringView(kAudioProtocol)},
        {"socket_generation"_L1, static_cast<qint64>(info.socketGeneration)},
    };
    insertText(message, "language_hint"_L1, info.languageHint);
    insertText(message, "client_take_id"_L1, info.clientTakeId);
    if (!info.traceId.isEmpty()) {
        message.insert("trace_id"_L1, info.traceId);
        message.insert("traceparent"_L1,
                       info.traceparent.isEmpty() ? traceparentFor(info.traceId) : info.traceparent);
    }
    // The service wants to be told some app, so an unknown window counts as Kivi's own.
    const bool unknownWindow = info.appName.isEmpty() && info.appClass.isEmpty() && info.windowTitle.isEmpty();
    const QString appName = unknownWindow ? u"Kivi"_s : info.appName;
    QJsonObject app;
    insertText(message, "frontmost_app"_L1, appName);
    insertText(app, "app_name"_L1, appName);
    insertText(app, "bundle_id"_L1, unknownWindow ? u"kivi"_s : info.appClass);
    insertText(app, "window_title"_L1, info.windowTitle);
    message.insert("app_context"_L1, app);
    insertText(message, "general_app_style_preset"_L1, info.stylePreset);
    if (info.idleTimeoutSecs > 0)
        message.insert("idle_timeout_secs"_L1, info.idleTimeoutSecs);
    return message;
}

QJsonObject endOfSpeechMessage(const QString &traceId, const QString &stylePreset, const QString &languageHint,
                               const QJsonObject &audioManifest, const Kivi::ScreenContext &screen) {
    QJsonObject message = screenContextJson(screen);
    message.insert("type"_L1, "end_of_speech"_L1);
    message.insert("evidence_capture_enabled"_L1, false);
    if (!audioManifest.isEmpty())
        message.insert("audio_manifest"_L1, audioManifest);
    insertText(message, "trace_id"_L1, traceId);
    insertText(message, "general_app_style_preset"_L1, stylePreset);
    insertText(message, "language_hint"_L1, languageHint);
    return message;
}

bool declaredClean(const QJsonObject &reply) {
    const QJsonValue degraded = reply.value("formatting_degraded"_L1);
    const QJsonValue suspect = reply.value("output_suspect"_L1);
    return degraded.isBool() && !degraded.toBool() && suspect.isBool() && !suspect.toBool();
}

ServerMessage parseServerMessage(const QJsonObject &object) {
    ServerMessage message;
    message.kind = kindOf(object.value("type"_L1).toString());
    message.sessionId = object.value("session_id"_L1).toString();
    message.socketGeneration = static_cast<quint32>(integer(object, "socket_generation"_L1));
    switch (message.kind) {
    case ServerMessage::Kind::Ack:
        for (const QJsonValue &protocol : object.value("audio_protocols"_L1).toArray())
            message.audioProtocols.append(protocol.toString());
        break;
    case ServerMessage::Kind::Ready:
        message.audioProtocol = object.value("audio_protocol"_L1).toString();
        message.replayFromSequence = integer(object, "replay_from_sequence"_L1);
        break;
    case ServerMessage::Kind::AudioAck:
    case ServerMessage::Kind::AudioIncomplete:
        message.highestContiguousSequence = integer(object, "highest_contiguous_sequence"_L1);
        message.acceptedFrameCount = integer(object, "accepted_frame_count"_L1);
        message.missing = missingRanges(object);
        break;
    case ServerMessage::Kind::AudioComplete:
        message.frameCount = integer(object, "frame_count"_L1);
        message.pcmSha256 = object.value("pcm_sha256"_L1).toString().trimmed();
        break;
    case ServerMessage::Kind::Interim:
        message.text = object.value("text"_L1).toString();
        break;
    case ServerMessage::Kind::FormattingProgress:
        message.expectedFormatMs = object.value("expected_format_ms"_L1).toDouble();
        break;
    case ServerMessage::Kind::Final:
        readFinal(object, message);
        break;
    case ServerMessage::Kind::Error:
        message.errorCode = object.value("code"_L1).toString();
        message.errorMessage = object.value("message"_L1).toString();
        break;
    case ServerMessage::Kind::AuthRefreshAck:
        message.refused = object.value("ok"_L1).isBool() && !isTrue(object, "ok"_L1);
        break;
    case ServerMessage::Kind::Pong:
    case ServerMessage::Kind::Other:
        break;
    }
    return message;
}

} // namespace kivi::take

#include "store/retainedaudio.h"

#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QJsonValue>
#include <QStringList>
#include <QSaveFile>
#include <QtEndian>

#include <algorithm>
#include <cmath>
#include <limits>

namespace Kivi {

namespace {

constexpr qint64 kMaxMetaFileBytes = 1024 * 1024;
constexpr qint64 kMaxWavFileBytes = RetainedAudioStore::MaxTakeBytes + 1024 * 1024;
const QString kFormat = QStringLiteral("pcm16-wav");

QString isoString(const QDateTime &value) {
    return value.toUTC().toString(Qt::ISODateWithMs);
}

QDateTime parseIso(const QString &value) {
    QDateTime parsed = QDateTime::fromString(value, Qt::ISODateWithMs);
    if (!parsed.isValid())
        parsed = QDateTime::fromString(value, Qt::ISODate);
    return parsed.isValid() ? parsed.toUTC() : QDateTime();
}

bool jsonInteger(const QJsonObject &object, const QString &key, qint64 min,
                 qint64 max, qint64 *out) {
    const QJsonValue value = object.value(key);
    if (!value.isDouble())
        return false;
    const double number = value.toDouble();
    if (!std::isfinite(number) || number != std::floor(number))
        return false;
    if (number < static_cast<double>(min) || number > static_cast<double>(max))
        return false;
    *out = static_cast<qint64>(number);
    return true;
}

bool metaMarksResolved(const QJsonObject &meta) {
    if (meta.value(QStringLiteral("resolved")).toBool(false))
        return true;
    for (const QString &key :
         {QStringLiteral("status"), QStringLiteral("state")}) {
        const QString value =
            meta.value(key).toString().trimmed().toLower();
        if (value == QStringLiteral("resolved"))
            return true;
    }
    return false;
}

QString wavPath(const QString &directory, const QString &takeId) {
    return directory + QLatin1Char('/') + takeId + QStringLiteral(".wav");
}

QString metaPath(const QString &directory, const QString &takeId) {
    return directory + QLatin1Char('/') + takeId + QStringLiteral(".json");
}

void appendU16(QByteArray &buffer, quint16 value) {
    char bytes[2];
    qToLittleEndian(value, bytes);
    buffer.append(bytes, 2);
}

void appendU32(QByteArray &buffer, quint32 value) {
    char bytes[4];
    qToLittleEndian(value, bytes);
    buffer.append(bytes, 4);
}

quint16 readU16(const char *data) {
    return qFromLittleEndian<quint16>(data);
}

quint32 readU32(const char *data) {
    return qFromLittleEndian<quint32>(data);
}

QByteArray buildWavHeader(quint32 dataSize, int sampleRate, int channels) {
    QByteArray header;
    header.reserve(44);
    header.append("RIFF", 4);
    appendU32(header, 36u + dataSize);
    header.append("WAVE", 4);
    header.append("fmt ", 4);
    appendU32(header, 16);
    appendU16(header, 1); // PCM
    appendU16(header, static_cast<quint16>(channels));
    appendU32(header, static_cast<quint32>(sampleRate));
    appendU32(header, static_cast<quint32>(sampleRate) *
                          static_cast<quint32>(channels) * 2u);
    appendU16(header, static_cast<quint16>(channels * 2));
    appendU16(header, 16);
    header.append("data", 4);
    appendU32(header, dataSize);
    return header;
}

} // namespace

RetainedAudioStore::RetainedAudioStore(const QString &directory)
    : m_directory(directory) {}

QString RetainedAudioStore::directory() const {
    return m_directory;
}

QString RetainedAudioStore::lastError() const {
    return m_lastError;
}

bool RetainedAudioStore::isValidTakeId(const QString &takeId) {
    if (takeId.isEmpty() || takeId.size() > 128)
        return false;
    for (int i = 0; i < takeId.size(); ++i) {
        const ushort ch = takeId.at(i).unicode();
        const bool ascii = ch < 128;
        const bool alpha = ascii && ((ch >= 'a' && ch <= 'z') ||
                                     (ch >= 'A' && ch <= 'Z'));
        const bool digit = ascii && ch >= '0' && ch <= '9';
        const bool separator = ascii && (ch == '-' || ch == '_');
        if (!(alpha || digit || (i > 0 && separator)))
            return false;
    }
    return true;
}

qint64 RetainedAudioStore::durationMsFor(const QByteArray &pcm16,
                                         int sampleRate, int channels) {
    if (sampleRate <= 0 || channels <= 0 || pcm16.isEmpty())
        return 0;
    const qint64 frameBytes = 2LL * channels;
    if (pcm16.size() % frameBytes != 0)
        return 0;
    const qint64 frames = pcm16.size() / frameBytes;
    return (frames * 1000LL) / sampleRate;
}

bool RetainedAudioStore::ensureDirectory(QString *error) const {
    if (m_directory.trimmed().isEmpty()) {
        *error = QStringLiteral("retained audio directory is not set");
        return false;
    }
    QDir dir(m_directory);
    if (!dir.exists() && !QDir().mkpath(m_directory)) {
        *error = QStringLiteral("could not create retained audio directory: %1")
                     .arg(m_directory);
        return false;
    }
    QFile::setPermissions(m_directory, QFileDevice::ReadOwner |
                                           QFileDevice::WriteOwner |
                                           QFileDevice::ExeOwner);
    return true;
}

bool RetainedAudioStore::readMeta(const QString &path,
                                  const QString &expectedTakeId,
                                  QJsonObject *meta, QString *error) {
    QFile file(path);
    if (!file.exists()) {
        *error = QStringLiteral("metadata file is missing");
        return false;
    }
    if (file.size() <= 0 || file.size() > kMaxMetaFileBytes) {
        *error = QStringLiteral("metadata file has an unexpected size");
        return false;
    }
    if (!file.open(QIODevice::ReadOnly)) {
        *error = QStringLiteral("metadata file could not be opened: %1")
                     .arg(file.errorString());
        return false;
    }
    QJsonParseError parseError;
    const QJsonDocument document =
        QJsonDocument::fromJson(file.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError ||
        !document.isObject()) {
        *error = QStringLiteral("metadata is not a JSON object");
        return false;
    }
    const QJsonObject source = document.object();

    const QJsonValue takeValue = source.value(QStringLiteral("takeId"));
    if (!takeValue.isString() ||
        takeValue.toString() != expectedTakeId) {
        *error = QStringLiteral("metadata takeId does not match its filename");
        return false;
    }

    QString ownerId;
    const QJsonValue ownerValue = source.value(QStringLiteral("ownerId"));
    if (!ownerValue.isUndefined() && !ownerValue.isNull()) {
        if (!ownerValue.isString()) {
            *error = QStringLiteral("metadata ownerId is not a string");
            return false;
        }
        ownerId = ownerValue.toString();
    }

    qint64 sampleRate = 0;
    qint64 channels = 0;
    qint64 bytes = 0;
    qint64 durationMs = 0;
    if (!jsonInteger(source, QStringLiteral("sampleRate"), 1, 768000,
                     &sampleRate) ||
        !jsonInteger(source, QStringLiteral("channels"), 1, 8, &channels) ||
        !jsonInteger(source, QStringLiteral("bytes"), 0, MaxTakeBytes,
                     &bytes) ||
        !jsonInteger(source, QStringLiteral("durationMs"), 0,
                     std::numeric_limits<qint64>::max(), &durationMs)) {
        *error = QStringLiteral("metadata has invalid audio fields");
        return false;
    }

    const QDateTime createdAt =
        parseIso(source.value(QStringLiteral("createdAt")).toString());
    if (!createdAt.isValid()) {
        *error = QStringLiteral("metadata createdAt is not a valid timestamp");
        return false;
    }

    QJsonObject normalized = source;
    normalized.insert(QStringLiteral("takeId"), expectedTakeId);
    normalized.insert(QStringLiteral("ownerId"), ownerId);
    normalized.insert(QStringLiteral("createdAt"), isoString(createdAt));
    normalized.insert(QStringLiteral("durationMs"), durationMs);
    normalized.insert(QStringLiteral("sampleRate"), sampleRate);
    normalized.insert(QStringLiteral("channels"), channels);
    normalized.insert(QStringLiteral("bytes"), bytes);
    normalized.insert(QStringLiteral("format"), kFormat);
    normalized.insert(QStringLiteral("version"), FormatVersion);
    *meta = normalized;
    return true;
}

bool RetainedAudioStore::parseWavHeader(QFile &file, QString *error,
                                        int *sampleRate, int *channels,
                                        qint64 *dataOffset,
                                        qint64 *dataSize) {
    const qint64 fileSize = file.size();
    if (fileSize < 44) {
        *error = QStringLiteral("WAV file is too short");
        return false;
    }
    if (fileSize > kMaxWavFileBytes) {
        *error = QStringLiteral("WAV file is unexpectedly large");
        return false;
    }
    if (!file.seek(0)) {
        *error = QStringLiteral("WAV file could not be read");
        return false;
    }
    const QByteArray riff = file.read(12);
    if (riff.size() != 12 || riff.mid(0, 4) != "RIFF" ||
        riff.mid(8, 4) != "WAVE") {
        *error = QStringLiteral("not a RIFF/WAVE file");
        return false;
    }

    bool haveFmt = false;
    bool haveData = false;
    int parsedRate = 0;
    int parsedChannels = 0;
    qint64 parsedDataOffset = 0;
    qint64 parsedDataSize = 0;
    qint64 pos = 12;

    while (pos + 8 <= fileSize) {
        if (!file.seek(pos)) {
            *error = QStringLiteral("WAV chunk header could not be read");
            return false;
        }
        const QByteArray chunkHeader = file.read(8);
        if (chunkHeader.size() != 8) {
            *error = QStringLiteral("truncated WAV chunk header");
            return false;
        }
        const QByteArray chunkId = chunkHeader.left(4);
        const quint32 chunkSize =
            readU32(chunkHeader.constData() + 4);
        const qint64 payloadOffset = pos + 8;
        if (static_cast<qint64>(chunkSize) > fileSize - payloadOffset) {
            *error = QStringLiteral("truncated WAV chunk data");
            return false;
        }

        if (chunkId == "fmt ") {
            if (chunkSize < 16) {
                *error = QStringLiteral("WAV fmt chunk is too short");
                return false;
            }
            const QByteArray fmt = file.read(16);
            if (fmt.size() != 16) {
                *error = QStringLiteral("WAV fmt chunk could not be read");
                return false;
            }
            const quint16 audioFormat = readU16(fmt.constData());
            const quint16 nChannels = readU16(fmt.constData() + 2);
            const quint32 nRate = readU32(fmt.constData() + 4);
            const quint16 blockAlign = readU16(fmt.constData() + 12);
            const quint16 bits = readU16(fmt.constData() + 14);
            if (audioFormat != 1 || bits != 16) {
                *error = QStringLiteral("WAV is not 16-bit PCM");
                return false;
            }
            if (nChannels < 1 || nChannels > 8) {
                *error = QStringLiteral("WAV channel count is unsupported");
                return false;
            }
            if (nRate < 1 || nRate > 768000) {
                *error = QStringLiteral("WAV sample rate is unsupported");
                return false;
            }
            if (blockAlign != 0 && blockAlign != nChannels * 2) {
                *error = QStringLiteral("WAV block alignment is inconsistent");
                return false;
            }
            parsedChannels = static_cast<int>(nChannels);
            parsedRate = static_cast<int>(nRate);
            haveFmt = true;
        } else if (chunkId == "data") {
            parsedDataOffset = payloadOffset;
            parsedDataSize = static_cast<qint64>(chunkSize);
            haveData = true;
        }

        if (haveFmt && haveData)
            break;
        pos = payloadOffset + static_cast<qint64>(chunkSize) +
              (chunkSize & 1u);
    }

    if (!haveFmt) {
        *error = QStringLiteral("WAV has no fmt chunk");
        return false;
    }
    if (!haveData) {
        *error = QStringLiteral("WAV has no data chunk");
        return false;
    }
    if (parsedDataSize % (2LL * parsedChannels) != 0) {
        *error = QStringLiteral("WAV data is not a whole number of frames");
        return false;
    }

    *sampleRate = parsedRate;
    *channels = parsedChannels;
    *dataOffset = parsedDataOffset;
    *dataSize = parsedDataSize;
    return true;
}

QVector<RetainedAudioStore::Entry>
RetainedAudioStore::scanEntries(const QString &directory, int *skipped) {
    QVector<Entry> entries;
    if (skipped)
        *skipped = 0;
    if (directory.trimmed().isEmpty())
        return entries;
    QDir dir(directory);
    if (!dir.exists())
        return entries;

    const QFileInfoList files =
        dir.entryInfoList({QStringLiteral("*.json")}, QDir::Files,
                          QDir::Name);
    for (const QFileInfo &info : files) {
        const QString takeId = info.completeBaseName();
        if (!isValidTakeId(takeId)) {
            if (skipped)
                ++(*skipped);
            continue;
        }
        QJsonObject meta;
        QString error;
        if (!readMeta(info.absoluteFilePath(), takeId, &meta, &error)) {
            if (skipped)
                ++(*skipped);
            continue;
        }
        const QString audioPath = wavPath(directory, takeId);
        QFile audio(audioPath);
        if (!audio.exists() || !audio.open(QIODevice::ReadOnly)) {
            if (skipped)
                ++(*skipped);
            continue;
        }
        int sampleRate = 0;
        int channels = 0;
        qint64 dataOffset = 0;
        qint64 dataSize = 0;
        if (!parseWavHeader(audio, &error, &sampleRate, &channels,
                            &dataOffset, &dataSize)) {
            if (skipped)
                ++(*skipped);
            continue;
        }
        const qint64 metaRate = meta.value(QStringLiteral("sampleRate")).toInteger();
        const qint64 metaChannels = meta.value(QStringLiteral("channels")).toInteger();
        const qint64 metaBytes = meta.value(QStringLiteral("bytes")).toInteger();
        if (metaRate != sampleRate || metaChannels != channels ||
            metaBytes != dataSize) {
            if (skipped)
                ++(*skipped);
            continue;
        }

        Entry entry;
        entry.takeId = takeId;
        entry.ownerId = meta.value(QStringLiteral("ownerId")).toString();
        entry.createdAt =
            parseIso(meta.value(QStringLiteral("createdAt")).toString());
        entry.meta = meta;
        entry.bytes = metaBytes;
        entry.resolved = metaMarksResolved(meta);
        entries.append(entry);
    }
    return entries;
}

bool RetainedAudioStore::deleteTakeFiles(const QString &directory,
                                         const QString &takeId,
                                         QString *error) {
    bool ok = true;
    QStringList failed;
    for (const QString &path :
         {wavPath(directory, takeId), metaPath(directory, takeId)}) {
        if (!QFileInfo::exists(path))
            continue;
        if (!QFile::remove(path)) {
            ok = false;
            failed.append(path);
        }
    }
    if (!ok && error)
        *error = QStringLiteral("could not delete retained audio file: %1")
                     .arg(failed.join(QStringLiteral(", ")));
    return ok;
}

bool RetainedAudioStore::save(const QString &takeId, const QString &ownerId,
                              const QByteArray &pcm16, int sampleRate,
                              int channels, const QJsonObject &meta) {
    m_lastError.clear();

    if (!isValidTakeId(takeId)) {
        m_lastError =
            QStringLiteral("invalid take id: must be 1-128 ASCII letters, "
                           "digits, '-' or '_'");
        return false;
    }
    if (pcm16.isEmpty()) {
        m_lastError = QStringLiteral("PCM audio is empty");
        return false;
    }
    if (sampleRate < 1 || sampleRate > 768000) {
        m_lastError = QStringLiteral("sample rate is out of range");
        return false;
    }
    if (channels < 1 || channels > 8) {
        m_lastError = QStringLiteral("channel count is out of range");
        return false;
    }
    const qint64 bytes = pcm16.size();
    if (bytes > MaxTakeBytes) {
        m_lastError = QStringLiteral("take exceeds the 1 GiB retained audio limit");
        return false;
    }
    if (bytes % (2LL * channels) != 0) {
        m_lastError =
            QStringLiteral("PCM length is not a whole number of 16-bit frames");
        return false;
    }
    if (bytes > 0xFFFFFFFFLL - 36LL) {
        m_lastError = QStringLiteral("take is too large for a WAV file");
        return false;
    }

    QString error;
    if (!ensureDirectory(&error)) {
        m_lastError = error;
        return false;
    }

    int skipped = 0;
    const QVector<Entry> entries = scanEntries(m_directory, &skipped);
    const Entry *existing = nullptr;
    qint64 otherCount = 0;
    qint64 otherBytes = 0;
    for (const Entry &entry : entries) {
        if (entry.takeId == takeId) {
            existing = &entry;
            continue;
        }
        ++otherCount;
        otherBytes += entry.bytes;
    }
    const bool overwriting =
        QFileInfo::exists(wavPath(m_directory, takeId)) ||
        QFileInfo::exists(metaPath(m_directory, takeId));

    if (otherCount >= MaxTakes) {
        m_lastError = QStringLiteral(
            "retained audio limit reached (100 takes); remove resolved "
            "takes before saving more");
        return false;
    }
    if (otherBytes + bytes > MaxTotalBytes) {
        m_lastError = QStringLiteral(
            "retained audio limit reached (1 GiB); remove resolved takes "
            "before saving more");
        return false;
    }

    QDateTime createdAt;
    if (meta.contains(QStringLiteral("createdAt"))) {
        createdAt =
            parseIso(meta.value(QStringLiteral("createdAt")).toString());
    }
    if (!createdAt.isValid() && existing)
        createdAt = existing->createdAt;
    if (!createdAt.isValid())
        createdAt = QDateTime::currentDateTimeUtc();

    const qint64 durationMs =
        durationMsFor(pcm16, sampleRate, channels);

    QJsonObject stored = meta;
    stored.insert(QStringLiteral("takeId"), takeId);
    stored.insert(QStringLiteral("ownerId"), ownerId);
    stored.insert(QStringLiteral("createdAt"), isoString(createdAt));
    stored.insert(QStringLiteral("durationMs"), durationMs);
    stored.insert(QStringLiteral("sampleRate"), sampleRate);
    stored.insert(QStringLiteral("channels"), channels);
    stored.insert(QStringLiteral("bytes"), bytes);
    stored.insert(QStringLiteral("format"), kFormat);
    stored.insert(QStringLiteral("version"), FormatVersion);

    const QString audioPath = wavPath(m_directory, takeId);
    const QString metadataPath = metaPath(m_directory, takeId);

    {
        QSaveFile wav(audioPath);
        wav.setDirectWriteFallback(false);
        if (!wav.open(QIODevice::WriteOnly)) {
            m_lastError = QStringLiteral("could not write retained audio: %1")
                              .arg(wav.errorString());
            return false;
        }
        wav.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
        const QByteArray header =
            buildWavHeader(static_cast<quint32>(bytes), sampleRate, channels);
        if (wav.write(header) != header.size() ||
            wav.write(pcm16) != pcm16.size()) {
            const QString reason = wav.errorString();
            wav.cancelWriting();
            m_lastError =
                QStringLiteral("could not write retained audio: %1").arg(reason);
            return false;
        }
        if (!wav.commit()) {
            m_lastError = QStringLiteral("could not commit retained audio: %1")
                              .arg(wav.errorString());
            return false;
        }
        QFile::setPermissions(audioPath, QFileDevice::ReadOwner |
                                             QFileDevice::WriteOwner);
    }

    const QByteArray json = QJsonDocument(stored).toJson(QJsonDocument::Compact);
    {
        QSaveFile metadataFile(metadataPath);
        metadataFile.setDirectWriteFallback(false);
        if (!metadataFile.open(QIODevice::WriteOnly)) {
            const QString reason = metadataFile.errorString();
            QFile::remove(audioPath);
            QFile::remove(metadataPath);
            m_lastError =
                QStringLiteral("could not write retained audio metadata: %1")
                    .arg(reason);
            return false;
        }
        metadataFile.setPermissions(QFileDevice::ReadOwner |
                                    QFileDevice::WriteOwner);
        if (metadataFile.write(json) != json.size()) {
            const QString reason = metadataFile.errorString();
            metadataFile.cancelWriting();
            QFile::remove(audioPath);
            QFile::remove(metadataPath);
            m_lastError =
                QStringLiteral("could not write retained audio metadata: %1")
                    .arg(reason);
            return false;
        }
        if (!metadataFile.commit()) {
            const QString reason = metadataFile.errorString();
            QFile::remove(audioPath);
            QFile::remove(metadataPath);
            m_lastError =
                QStringLiteral("could not commit retained audio metadata: %1")
                    .arg(reason);
            return false;
        }
        QFile::setPermissions(metadataPath, QFileDevice::ReadOwner |
                                                QFileDevice::WriteOwner);
    }

    Q_UNUSED(overwriting);
    Q_UNUSED(skipped);
    return true;
}

bool RetainedAudioStore::load(const QString &takeId, QByteArray *pcm16,
                              QJsonObject *meta) {
    m_lastError.clear();
    if (!isValidTakeId(takeId)) {
        m_lastError = QStringLiteral("invalid take id");
        return false;
    }
    if (m_directory.trimmed().isEmpty()) {
        m_lastError = QStringLiteral("retained audio directory is not set");
        return false;
    }

    const QString audioPath = wavPath(m_directory, takeId);
    QFile audio(audioPath);
    if (!audio.exists()) {
        m_lastError =
            QStringLiteral("retained audio not found for take %1").arg(takeId);
        return false;
    }
    if (!audio.open(QIODevice::ReadOnly)) {
        m_lastError = QStringLiteral("could not open retained audio: %1")
                          .arg(audio.errorString());
        return false;
    }

    QString error;
    int sampleRate = 0;
    int channels = 0;
    qint64 dataOffset = 0;
    qint64 dataSize = 0;
    if (!parseWavHeader(audio, &error, &sampleRate, &channels, &dataOffset,
                        &dataSize)) {
        m_lastError =
            QStringLiteral("retained audio for take %1 is corrupt: %2")
                .arg(takeId, error);
        return false;
    }

    QByteArray pcm;
    if (pcm16) {
        if (!audio.seek(dataOffset)) {
            m_lastError =
                QStringLiteral("could not read retained audio for take %1")
                    .arg(takeId);
            return false;
        }
        pcm = audio.read(dataSize);
        if (pcm.size() != dataSize) {
            m_lastError =
                QStringLiteral("retained audio for take %1 is truncated")
                    .arg(takeId);
            return false;
        }
    }

    QJsonObject metadata;
    QString metaError;
    if (!readMeta(metaPath(m_directory, takeId), takeId, &metadata,
                  &metaError) ||
        metadata.value(QStringLiteral("sampleRate")).toInteger() !=
            sampleRate ||
        metadata.value(QStringLiteral("channels")).toInteger() != channels ||
        metadata.value(QStringLiteral("bytes")).toInteger() != dataSize) {
        metadata = QJsonObject{};
        metadata.insert(QStringLiteral("takeId"), takeId);
        metadata.insert(QStringLiteral("ownerId"), QString());
        QDateTime created = QFileInfo(audioPath).lastModified().toUTC();
        if (!created.isValid())
            created = QDateTime::currentDateTimeUtc();
        metadata.insert(QStringLiteral("createdAt"), isoString(created));
        const qint64 frames = dataSize / (2LL * channels);
        metadata.insert(QStringLiteral("durationMs"),
                        (frames * 1000LL) / sampleRate);
        metadata.insert(QStringLiteral("sampleRate"), sampleRate);
        metadata.insert(QStringLiteral("channels"), channels);
        metadata.insert(QStringLiteral("bytes"), dataSize);
        metadata.insert(QStringLiteral("format"), kFormat);
        metadata.insert(QStringLiteral("version"), FormatVersion);
    }

    if (pcm16)
        *pcm16 = pcm;
    if (meta)
        *meta = metadata;
    return true;
}

QVariantList RetainedAudioStore::list(const QString &ownerId) const {
    m_lastError.clear();
    int skipped = 0;
    QVector<Entry> entries = scanEntries(m_directory, &skipped);
    if (!ownerId.isEmpty()) {
        entries.erase(
            std::remove_if(entries.begin(), entries.end(),
                           [&ownerId](const Entry &entry) {
                               return entry.ownerId != ownerId;
                           }),
            entries.end());
    }
    std::sort(entries.begin(), entries.end(),
              [](const Entry &a, const Entry &b) {
                  if (a.createdAt != b.createdAt)
                      return a.createdAt > b.createdAt;
                  return a.takeId < b.takeId;
              });

    QVariantList result;
    result.reserve(entries.size());
    for (const Entry &entry : entries)
        result.append(entry.meta.toVariantMap());
    if (skipped > 0) {
        m_lastError =
            QStringLiteral("ignored %1 unreadable retained audio entries")
                .arg(skipped);
    }
    return result;
}

bool RetainedAudioStore::contains(const QString &takeId) const {
    m_lastError.clear();
    if (!isValidTakeId(takeId)) {
        m_lastError = QStringLiteral("invalid take id");
        return false;
    }
    if (m_directory.trimmed().isEmpty())
        return false;
    QFile audio(wavPath(m_directory, takeId));
    if (!audio.exists()) {
        m_lastError = QStringLiteral("retained audio not found for take %1")
                          .arg(takeId);
        return false;
    }
    if (!audio.open(QIODevice::ReadOnly)) {
        m_lastError = QStringLiteral("could not open retained audio: %1")
                          .arg(audio.errorString());
        return false;
    }
    QString error;
    int sampleRate = 0;
    int channels = 0;
    qint64 dataOffset = 0;
    qint64 dataSize = 0;
    if (!parseWavHeader(audio, &error, &sampleRate, &channels, &dataOffset,
                        &dataSize)) {
        m_lastError =
            QStringLiteral("retained audio for take %1 is corrupt: %2")
                .arg(takeId, error);
        return false;
    }
    return true;
}

bool RetainedAudioStore::remove(const QString &takeId) {
    m_lastError.clear();
    if (!isValidTakeId(takeId)) {
        m_lastError = QStringLiteral("invalid take id");
        return false;
    }
    if (m_directory.trimmed().isEmpty()) {
        m_lastError = QStringLiteral("retained audio directory is not set");
        return false;
    }
    QString error;
    if (!deleteTakeFiles(m_directory, takeId, &error)) {
        m_lastError = error;
        return false;
    }
    return true;
}

bool RetainedAudioStore::clearOwner(const QString &ownerId) {
    m_lastError.clear();
    int skipped = 0;
    const QVector<Entry> entries = scanEntries(m_directory, &skipped);
    bool ok = true;
    QString firstError;
    for (const Entry &entry : entries) {
        if (entry.ownerId != ownerId)
            continue;
        QString error;
        if (!deleteTakeFiles(m_directory, entry.takeId, &error)) {
            ok = false;
            if (firstError.isEmpty())
                firstError = error;
        }
    }
    if (!ok)
        m_lastError = firstError;
    return ok;
}

int RetainedAudioStore::purgeBefore(const QString &ownerId, const QDateTime &beforeUtc,
                                    const QString &orgId, const QString &workspaceId) {
    m_lastError.clear();
    if (!beforeUtc.isValid() || m_directory.trimmed().isEmpty())
        return 0;
    int skipped = 0;
    const QVector<Entry> entries = scanEntries(m_directory, &skipped);
    int removed = 0;
    bool failed = false;
    QString firstError;
    for (const Entry &entry : entries) {
        if (!ownerId.isEmpty() && entry.ownerId != ownerId)
            continue;
        if (!entry.createdAt.isValid() || entry.createdAt >= beforeUtc.toUTC())
            continue;
        if (!orgId.isEmpty() && entry.meta.value(QStringLiteral("orgId")).toString() != orgId)
            continue;
        if (!workspaceId.isEmpty() && entry.meta.value(QStringLiteral("workspaceId")).toString() != workspaceId)
            continue;
        QString error;
        if (deleteTakeFiles(m_directory, entry.takeId, &error)) {
            ++removed;
        } else {
            failed = true;
            if (firstError.isEmpty())
                firstError = error;
        }
    }
    if (failed) {
        m_lastError = firstError;
        return -1;
    }
    Q_UNUSED(skipped);
    return removed;
}

bool RetainedAudioStore::clearAll() {
    m_lastError.clear();
    if (m_directory.trimmed().isEmpty()) {
        m_lastError = QStringLiteral("retained audio directory is not set");
        return false;
    }
    QDir dir(m_directory);
    if (!dir.exists())
        return true;
    bool ok = true;
    QStringList failed;
    const QFileInfoList files =
        dir.entryInfoList({QStringLiteral("*.json"), QStringLiteral("*.wav")},
                          QDir::Files, QDir::Name);
    for (const QFileInfo &info : files) {
        const QString takeId = info.completeBaseName();
        if (!isValidTakeId(takeId))
            continue;
        if (!QFile::remove(info.absoluteFilePath())) {
            ok = false;
            failed.append(info.absoluteFilePath());
        }
    }
    if (!ok) {
        m_lastError = QStringLiteral("could not delete retained audio file: %1")
                          .arg(failed.join(QStringLiteral(", ")));
    }
    return ok;
}

int RetainedAudioStore::pruneForLimit(const QString &ownerId) {
    m_lastError.clear();
    int skipped = 0;
    const QVector<Entry> entries = scanEntries(m_directory, &skipped);
    qint64 count = entries.size();
    qint64 bytes = 0;
    for (const Entry &entry : entries)
        bytes += entry.bytes;

    QVector<Entry> candidates;
    for (const Entry &entry : entries) {
        if (!entry.resolved)
            continue;
        if (!ownerId.isEmpty() && entry.ownerId != ownerId)
            continue;
        candidates.append(entry);
    }
    std::sort(candidates.begin(), candidates.end(),
              [](const Entry &a, const Entry &b) {
                  if (a.createdAt != b.createdAt)
                      return a.createdAt < b.createdAt;
                  return a.takeId < b.takeId;
              });

    int removed = 0;
    QString firstError;
    for (const Entry &entry : candidates) {
        if (count < MaxTakes && bytes < MaxTotalBytes)
            break;
        QString error;
        if (!deleteTakeFiles(m_directory, entry.takeId, &error)) {
            if (firstError.isEmpty())
                firstError = error;
            continue;
        }
        --count;
        bytes -= entry.bytes;
        ++removed;
    }

    if (count >= MaxTakes || bytes >= MaxTotalBytes) {
        m_lastError = QStringLiteral(
            "retained audio is still at or over the limit; unresolved takes "
            "were preserved");
        if (!firstError.isEmpty())
            m_lastError += QStringLiteral(" (%1)").arg(firstError);
    } else if (!firstError.isEmpty()) {
        m_lastError = firstError;
    }
    Q_UNUSED(skipped);
    return removed;
}

qint64 RetainedAudioStore::totalBytes(const QString &ownerId) const {
    m_lastError.clear();
    int skipped = 0;
    const QVector<Entry> entries = scanEntries(m_directory, &skipped);
    qint64 total = 0;
    for (const Entry &entry : entries) {
        if (!ownerId.isEmpty() && entry.ownerId != ownerId)
            continue;
        total += entry.bytes;
    }
    if (skipped > 0) {
        m_lastError =
            QStringLiteral("ignored %1 unreadable retained audio entries")
                .arg(skipped);
    }
    return total;
}

} // namespace Kivi

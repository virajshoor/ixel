#include "ziputils.h"

#include <QDataStream>
#include <QFile>
#include <QtEndian>
#include <zlib.h>

namespace {

quint16 u16(const QByteArray &data, qsizetype at) {
    if (at < 0 || at + 2 > data.size())
        return 0;
    return qFromLittleEndian<quint16>(reinterpret_cast<const uchar *>(data.constData() + at));
}

quint32 u32(const QByteArray &data, qsizetype at) {
    if (at < 0 || at + 4 > data.size())
        return 0;
    return qFromLittleEndian<quint32>(reinterpret_cast<const uchar *>(data.constData() + at));
}

void put16(QByteArray *data, quint16 value) {
    const quint16 little = qToLittleEndian(value);
    data->append(reinterpret_cast<const char *>(&little), 2);
}

void put32(QByteArray *data, quint32 value) {
    const quint32 little = qToLittleEndian(value);
    data->append(reinterpret_cast<const char *>(&little), 4);
}

bool inflateRaw(const QByteArray &input, qsizetype expectedSize, QByteArray *output) {
    output->resize(expectedSize);
    z_stream stream{};
    stream.next_in = reinterpret_cast<Bytef *>(const_cast<char *>(input.constData()));
    stream.avail_in = static_cast<uInt>(input.size());
    stream.next_out = reinterpret_cast<Bytef *>(output->data());
    stream.avail_out = static_cast<uInt>(output->size());
    if (inflateInit2(&stream, -MAX_WBITS) != Z_OK)
        return false;
    const int result = inflate(&stream, Z_FINISH);
    const bool ok = (result == Z_STREAM_END || result == Z_OK) && stream.total_out == static_cast<z_size_t>(expectedSize);
    output->resize(static_cast<qsizetype>(stream.total_out));
    inflateEnd(&stream);
    return ok;
}

QByteArray deflateRaw(const QByteArray &input) {
    z_stream stream{};
    if (deflateInit2(&stream, Z_BEST_COMPRESSION, Z_DEFLATED, -MAX_WBITS, 8, Z_DEFAULT_STRATEGY) != Z_OK)
        return {};
    QByteArray output;
    output.resize(static_cast<qsizetype>(compressBound(static_cast<uLong>(input.size()))));
    stream.next_in = reinterpret_cast<Bytef *>(const_cast<char *>(input.constData()));
    stream.avail_in = static_cast<uInt>(input.size());
    stream.next_out = reinterpret_cast<Bytef *>(output.data());
    stream.avail_out = static_cast<uInt>(output.size());
    const int result = deflate(&stream, Z_FINISH);
    if (result != Z_STREAM_END) {
        deflateEnd(&stream);
        return {};
    }
    output.resize(static_cast<qsizetype>(stream.total_out));
    deflateEnd(&stream);
    return output;
}

} // namespace

bool ZipUtils::readArchive(const QString &path, Archive *archive, QString *error) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        if (error) *error = file.errorString();
        return false;
    }
    const QByteArray zip = file.readAll();
    if (zip.size() < 22) {
        if (error) *error = QStringLiteral("The file is too small to be a zip archive.");
        return false;
    }

    qsizetype end = -1;
    const qsizetype first = qMax<qsizetype>(0, zip.size() - (65535 + 22));
    for (qsizetype i = zip.size() - 22; i >= first; --i) {
        if (u32(zip, i) == 0x06054b50) {
            end = i;
            break;
        }
    }
    if (end < 0) {
        if (error) *error = QStringLiteral("The zip archive has no end-of-central-directory record.");
        return false;
    }

    const quint16 count = u16(zip, end + 10);
    quint32 central = u32(zip, end + 16);
    for (quint16 index = 0; index < count; ++index) {
        if (central + 46 > static_cast<quint32>(zip.size()) || u32(zip, central) != 0x02014b50) {
            if (error) *error = QStringLiteral("The zip central directory is corrupt.");
            return false;
        }
        const quint16 method = u16(zip, central + 10);
        const quint32 compressedSize = u32(zip, central + 20);
        const quint32 uncompressedSize = u32(zip, central + 24);
        const quint16 nameLength = u16(zip, central + 28);
        const quint16 extraLength = u16(zip, central + 30);
        const quint16 commentLength = u16(zip, central + 32);
        const quint32 local = u32(zip, central + 42);
        const QString name = QString::fromUtf8(zip.mid(central + 46, nameLength));
        central += 46 + nameLength + extraLength + commentLength;

        if (method != 0 && method != 8)
            continue;
        if (local + 30 > static_cast<quint32>(zip.size()) || u32(zip, local) != 0x04034b50) {
            if (error) *error = QStringLiteral("A zip local header is corrupt.");
            return false;
        }
        const quint16 localNameLength = u16(zip, local + 26);
        const quint16 localExtraLength = u16(zip, local + 28);
        const qsizetype dataAt = local + 30 + localNameLength + localExtraLength;
        if (dataAt < 0 || dataAt + compressedSize > zip.size()) {
            if (error) *error = QStringLiteral("A zip entry points outside the archive.");
            return false;
        }
        const QByteArray compressed = zip.mid(dataAt, compressedSize);
        QByteArray contents;
        if (method == 0) {
            contents = compressed;
        } else if (!inflateRaw(compressed, uncompressedSize, &contents)) {
            if (error) *error = QStringLiteral("A zip entry could not be decompressed.");
            return false;
        }
        archive->entries.insert(name, contents);
    }
    return true;
}

QByteArray ZipUtils::writeArchive(const QHash<QString, QByteArray> &entries) {
    struct Written {
        QString name;
        quint32 crc = 0;
        quint32 compressedSize = 0;
        quint32 size = 0;
        quint32 localOffset = 0;
        quint16 method = 8;
    };

    QByteArray output;
    QList<Written> written;
    const quint16 version = 20;
    const quint16 dosTime = 0;
    const quint16 dosDate = static_cast<quint16>(((2026 - 1980) << 9) | (1 << 5) | 1);

    const QList<QString> names = entries.keys();
    for (const QString &name : names) {
        const QByteArray plain = entries.value(name);
        QByteArray compressed = deflateRaw(plain);
        quint16 method = 8;
        if (compressed.isEmpty() || compressed.size() >= plain.size()) {
            compressed = plain;
            method = 0;
        }

        Written item;
        item.name = name;
        item.crc = static_cast<quint32>(crc32(0, reinterpret_cast<const Bytef *>(plain.constData()), static_cast<uInt>(plain.size())));
        item.compressedSize = static_cast<quint32>(compressed.size());
        item.size = static_cast<quint32>(plain.size());
        item.localOffset = static_cast<quint32>(output.size());
        item.method = method;
        const QByteArray utf8Name = name.toUtf8();

        put32(&output, 0x04034b50);
        put16(&output, version);
        put16(&output, 0x0800); // UTF-8 names
        put16(&output, method);
        put16(&output, dosTime);
        put16(&output, dosDate);
        put32(&output, item.crc);
        put32(&output, item.compressedSize);
        put32(&output, item.size);
        put16(&output, static_cast<quint16>(utf8Name.size()));
        put16(&output, 0);
        output += utf8Name;
        output += compressed;
        written << item;
    }

    const quint32 centralOffset = static_cast<quint32>(output.size());
    for (const Written &item : written) {
        const QByteArray utf8Name = item.name.toUtf8();
        put32(&output, 0x02014b50);
        put16(&output, 0x031e); // created by Unix, zip 3.0
        put16(&output, version);
        put16(&output, 0x0800);
        put16(&output, item.method);
        put16(&output, dosTime);
        put16(&output, dosDate);
        put32(&output, item.crc);
        put32(&output, item.compressedSize);
        put32(&output, item.size);
        put16(&output, static_cast<quint16>(utf8Name.size()));
        put16(&output, 0);
        put16(&output, 0);
        put16(&output, 0);
        put16(&output, 0);
        put32(&output, 0);
        put32(&output, item.localOffset);
        output += utf8Name;
    }
    const quint32 centralSize = static_cast<quint32>(output.size()) - centralOffset;

    put32(&output, 0x06054b50);
    put16(&output, 0);
    put16(&output, 0);
    put16(&output, static_cast<quint16>(written.size()));
    put16(&output, static_cast<quint16>(written.size()));
    put32(&output, centralSize);
    put32(&output, centralOffset);
    put16(&output, 0);
    return output;
}

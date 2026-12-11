#include "legacydoc.h"

#include <QByteArray>
#include <QFile>
#include <QHash>
#include <QtEndian>

namespace {

constexpr quint32 EndOfChain = 0xfffffffe;
constexpr quint32 FreeSector = 0xffffffff;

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

quint64 u64(const QByteArray &data, qsizetype at) {
    if (at < 0 || at + 8 > data.size())
        return 0;
    return qFromLittleEndian<quint64>(reinterpret_cast<const uchar *>(data.constData() + at));
}

struct CompoundEntry {
    QString name;
    uchar type = 0;
    quint32 start = EndOfChain;
    quint64 size = 0;
};

struct CompoundFile {
    QByteArray bytes;
    int sectorSize = 0;
    int miniSectorSize = 0;
    quint32 miniCutoff = 4096;
    QVector<quint32> fat;
    QVector<quint32> miniFat;
    QByteArray miniStream;
    QHash<QString, CompoundEntry> entries;

    QByteArray sector(quint32 index) const {
        const qint64 at = (qint64(index) + 1) * sectorSize;
        if (at < 0 || at + sectorSize > bytes.size())
            return {};
        return bytes.mid(at, sectorSize);
    }

    bool open(const QString &path, QString *error) {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly)) {
            if (error) *error = file.errorString();
            return false;
        }
        bytes = file.readAll();
        if (bytes.size() < 512 || !bytes.startsWith(QByteArray::fromHex("d0cf11e0a1b11ae1"))) {
            if (error) *error = QStringLiteral("This is not an OLE compound document.");
            return false;
        }
        if (u16(bytes, 0x1c) != 0xfffe) {
            if (error) *error = QStringLiteral("The compound document byte order is invalid.");
            return false;
        }
        const int sectorShift = u16(bytes, 0x1e);
        const int miniShift = u16(bytes, 0x20);
        if (sectorShift < 7 || sectorShift > 12 || miniShift != 6) {
            if (error) *error = QStringLiteral("The compound document sector layout is unsupported.");
            return false;
        }
        sectorSize = 1 << sectorShift;
        miniSectorSize = 1 << miniShift;
        miniCutoff = u32(bytes, 0x38);

        QVector<quint32> difat;
        for (int i = 0; i < 109; ++i) {
            const quint32 value = u32(bytes, 0x4c + i * 4);
            if (value != FreeSector)
                difat << value;
        }
        quint32 difatSector = u32(bytes, 0x44);
        quint32 difatCount = u32(bytes, 0x48);
        for (quint32 i = 0; i < difatCount && difatSector != EndOfChain; ++i) {
            const QByteArray block = sector(difatSector);
            if (block.size() != sectorSize)
                break;
            for (int j = 0; j < sectorSize / 4 - 1; ++j) {
                const quint32 value = u32(block, j * 4);
                if (value != FreeSector)
                    difat << value;
            }
            difatSector = u32(block, sectorSize - 4);
        }

        const quint32 fatCount = u32(bytes, 0x2c);
        for (quint32 i = 0; i < qMin<quint32>(fatCount, difat.size()); ++i) {
            const QByteArray block = sector(difat.at(i));
            if (block.size() != sectorSize)
                continue;
            for (int at = 0; at < block.size(); at += 4)
                fat << u32(block, at);
        }
        if (fat.isEmpty()) {
            if (error) *error = QStringLiteral("The compound document has no readable allocation table.");
            return false;
        }

        const QByteArray directoryBytes = chain(u32(bytes, 0x30), 0);
        for (qsizetype at = 0; at + 128 <= directoryBytes.size(); at += 128) {
            CompoundEntry entry;
            const int nameLength = u16(directoryBytes, at + 64);
            if (nameLength >= 2) {
                QString name;
                for (int c = 0; c < nameLength / 2 - 1; ++c)
                    name += QChar(u16(directoryBytes, at + c * 2));
                entry.name = name;
            }
            entry.type = uchar(directoryBytes.at(at + 66));
            entry.start = u32(directoryBytes, at + 116);
            entry.size = u64(directoryBytes, at + 120);
            if (!entry.name.isEmpty())
                entries.insert(entry.name.toUpper(), entry);
        }
        const CompoundEntry root = entries.value(QStringLiteral("ROOT ENTRY"));
        if (root.start != EndOfChain)
            miniStream = chain(root.start, root.size);

        QVector<quint32> miniFatSectors;
        quint32 miniSector = u32(bytes, 0x3c);
        const quint32 miniCount = u32(bytes, 0x40);
        QHash<quint32, bool> seen;
        while (miniSector != EndOfChain && miniSector < quint32(fat.size()) && !seen.contains(miniSector) && miniFatSectors.size() < int(miniCount)) {
            seen.insert(miniSector, true);
            miniFatSectors << miniSector;
            miniSector = fat.at(miniSector);
        }
        for (const quint32 sectorIndex : miniFatSectors) {
            const QByteArray block = sector(sectorIndex);
            for (int at = 0; at < block.size(); at += 4)
                miniFat << u32(block, at);
        }
        return true;
    }

    QByteArray chain(quint32 start, quint64 size) const {
        QByteArray output;
        QHash<quint32, bool> seen;
        quint32 current = start;
        while (current != EndOfChain && current < quint32(fat.size()) && !seen.contains(current)) {
            seen.insert(current, true);
            output += sector(current);
            if (size && quint64(output.size()) >= size)
                break;
            current = fat.at(current);
        }
        if (size)
            output.truncate(qMin<quint64>(size, output.size()));
        return output;
    }

    QByteArray miniChain(quint32 start, quint64 size) const {
        QByteArray output;
        QHash<quint32, bool> seen;
        quint32 current = start;
        while (current != EndOfChain && current < quint32(miniFat.size()) && !seen.contains(current)) {
            seen.insert(current, true);
            const qint64 at = qint64(current) * miniSectorSize;
            if (at >= 0 && at + miniSectorSize <= miniStream.size())
                output += miniStream.mid(at, miniSectorSize);
            if (size && quint64(output.size()) >= size)
                break;
            current = miniFat.at(current);
        }
        if (size)
            output.truncate(qMin<quint64>(size, output.size()));
        return output;
    }

    QByteArray stream(const QString &name) const {
        const CompoundEntry entry = entries.value(name.toUpper());
        if (entry.type != 2 || entry.start == EndOfChain)
            return {};
        if (entry.size < miniCutoff)
            return miniChain(entry.start, entry.size);
        return chain(entry.start, entry.size);
    }
};

QString decodeCompressedByte(uchar byte) {
    static const char16_t highBytes[32] = {
        0x20ac, 0x0081, 0x201a, 0x0192, 0x201e, 0x2026, 0x2020, 0x2021,
        0x02c6, 0x2030, 0x0160, 0x2039, 0x0152, 0x008d, 0x017d, 0x008f,
        0x0090, 0x2018, 0x2019, 0x201c, 0x201d, 0x2022, 0x2013, 0x2014,
        0x02dc, 0x2122, 0x0161, 0x203a, 0x0153, 0x009d, 0x017e, 0x0178
    };
    if (byte >= 0x80 && byte <= 0x9f)
        return QString(QChar(highBytes[byte - 0x80]));
    return QString(QChar(byte));
}

QString cleanWordText(const QString &text, qsizetype mainCharacters) {
    QString clipped = mainCharacters >= 0 ? text.left(mainCharacters) : text;
    QString output;
    output.reserve(clipped.size());
    bool skipField = false;
    for (const QChar c : clipped) {
        const ushort u = c.unicode();
        if (u == 0x0013) {
            skipField = true;
            continue;
        }
        if (u == 0x0014) {
            skipField = false;
            continue;
        }
        if (u == 0x0015 || skipField)
            continue;
        if (u == '\r' || u == 0x0007)
            output += '\n';
        else if (u == 0x000b)
            output += QChar(0x2028);
        else if (u == 0x000c)
            output += QString(QChar(0x2028)) + QString(QChar(0x2028));
        else if (u >= 0x20 || u == '\t' || u == '\n')
            output += c;
    }
    while (output.endsWith('\n'))
        output.chop(1);
    return output;
}

bool extractPieceTableText(const QByteArray &word, const QByteArray &table, QString *text, QString *error) {
    if (word.size() < 0x1aa || u16(word, 0) != 0xa5ec) {
        if (error) *error = QStringLiteral("The WordDocument stream is not a Word binary document.");
        return false;
    }
    const quint32 fcClx = u32(word, 0x1a2);
    const quint32 lcbClx = u32(word, 0x1a6);
    const qint64 mainCharacters = u32(word, 0x4c);
    if (!lcbClx) {
        const quint32 begin = u32(word, 0x18);
        const quint32 end = qMin<quint32>(u32(word, 0x1c), word.size());
        if (begin >= end) {
            if (error) *error = QStringLiteral("The document has no readable text range.");
            return false;
        }
        QString legacy;
        for (quint32 at = begin; at + 1 < end; at += 2)
            legacy += QChar(u16(word, at));
        *text = cleanWordText(legacy, mainCharacters);
        return true;
    }
    if (quint64(fcClx) + lcbClx > quint64(table.size())) {
        if (error) *error = QStringLiteral("The DOC piece table points outside the table stream.");
        return false;
    }

    qsizetype at = fcClx;
    const qsizetype end = fcClx + lcbClx;
    QByteArray plc;
    while (at < end) {
        const uchar type = uchar(table.at(at));
        if (type == 1) {
            const quint16 skip = u16(table, at + 1);
            at += 3 + skip;
        } else if (type == 2) {
            const quint32 size = u32(table, at + 1);
            if (at + 5 + qint64(size) > end) {
                if (error) *error = QStringLiteral("The DOC piece table is truncated.");
                return false;
            }
            plc = table.mid(at + 5, size);
            break;
        } else {
            if (error) *error = QStringLiteral("The DOC piece table has an unknown block.");
            return false;
        }
    }
    if (plc.size() < 16 || (plc.size() - 4) % 12 != 0) {
        if (error) *error = QStringLiteral("The DOC piece table is malformed.");
        return false;
    }

    const int pieces = (plc.size() - 4) / 12;
    QString output;
    for (int piece = 0; piece < pieces; ++piece) {
        const quint32 cpStart = u32(plc, piece * 4);
        const quint32 cpEnd = u32(plc, (piece + 1) * 4);
        if (cpEnd <= cpStart)
            continue;
        const qsizetype pcd = (pieces + 1) * 4 + piece * 8;
        quint32 fc = u32(plc, pcd + 2);
        const bool compressed = fc & 0x40000000;
        fc &= 0x3fffffff;
        const quint32 characters = cpEnd - cpStart;
        if (compressed) {
            fc /= 2;
            if (quint64(fc) + characters > quint64(word.size())) {
                if (error) *error = QStringLiteral("A compressed DOC text piece is truncated.");
                return false;
            }
            for (quint32 i = 0; i < characters; ++i)
                output += decodeCompressedByte(uchar(word.at(fc + i)));
        } else {
            if (quint64(fc) + quint64(characters) * 2 > quint64(word.size())) {
                if (error) *error = QStringLiteral("A Unicode DOC text piece is truncated.");
                return false;
            }
            for (quint32 i = 0; i < characters; ++i)
                output += QChar(u16(word, fc + i * 2));
        }
    }
    *text = cleanWordText(output, mainCharacters);
    return true;
}

} // namespace

bool LegacyDoc::readText(const QString &path, QString *text, QString *error) {
    CompoundFile compound;
    if (!compound.open(path, error))
        return false;
    const QByteArray word = compound.stream(QStringLiteral("WordDocument"));
    if (word.isEmpty()) {
        if (error) *error = QStringLiteral("The DOC file has no WordDocument stream.");
        return false;
    }
    const bool tableOne = u16(word, 0x0a) & 0x0200;
    const QByteArray table = compound.stream(tableOne ? QStringLiteral("1Table") : QStringLiteral("0Table"));
    if (table.isEmpty()) {
        if (error) *error = QStringLiteral("The DOC file has no piece-table stream.");
        return false;
    }
    return extractPieceTableText(word, table, text, error);
}

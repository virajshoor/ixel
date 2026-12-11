#include "backend.h"

#include "documentio.h"
#include "mailmerge.h"
#include "revisiondata.h"
#include "revisionformat.h"

#include <QClipboard>
#include <QFileInfo>
#include <QGuiApplication>
#include <QImageReader>
#include <QMimeData>
#include <QQuickTextDocument>
#include <QRegularExpression>
#include <QTextBlock>
#include <QTextDocumentFragment>
#include <QTextList>
#include <QTextTable>
#include <QUrl>
#include <QThread>
#include <QPrintDialog>
#include <QPrinter>
#include <QWidget>
#include <memory>
#include <QDateTime>
#include <QLocale>
#include <QTextFragment>

using RevisionFormat::clearRevisionMarkup;
using RevisionFormat::revisionAuthor;
using RevisionFormat::revisionDate;
using RevisionFormat::revisionFormat;

namespace {

struct TextPart {
    int position = 0;
    int length = 0;
    QTextCharFormat format;
    QString text;
};

QList<TextPart> textPartsInRange(QTextDocument *document, int position, int length) {
    QList<TextPart> parts;
    if (!document || length <= 0)
        return parts;
    const int end = qMin(position + length, document->characterCount());
    for (QTextBlock block = document->begin(); block.isValid(); block = block.next()) {
        if (block.position() + block.length() < position)
            continue;
        if (block.position() >= end)
            break;
        for (auto it = block.begin(); !it.atEnd(); ++it) {
            const QTextFragment fragment = it.fragment();
            if (!fragment.isValid())
                continue;
            const int fragmentEnd = fragment.position() + fragment.length();
            const int start = qMax(position, fragment.position());
            const int stop = qMin(end, fragmentEnd);
            if (start < stop)
                parts.append({start, stop - start, fragment.charFormat(),
                              fragment.text().mid(start - fragment.position(), stop - start)});
        }
    }
    return parts;
}

void setFormatRange(QTextDocument *document, int position, int length, const QTextCharFormat &format) {
    QTextCursor cursor(document);
    cursor.setPosition(position);
    cursor.setPosition(position + length, QTextCursor::KeepAnchor);
    cursor.beginEditBlock();
    cursor.setCharFormat(format);
    cursor.endEditBlock();
}

void insertTextParts(QTextDocument *document, int position, const QList<TextPart> &parts) {
    QTextCursor cursor(document);
    cursor.setPosition(position);
    cursor.beginEditBlock();
    for (const TextPart &part : parts)
        cursor.insertText(part.text, part.format);
    cursor.endEditBlock();
}

bool revisionStampAt(QTextDocument *document, int position, int type, int revisionId, QString *author, QString *date) {
    if (position < 0)
        return false;
    const QList<TextPart> parts = textPartsInRange(document, position, 1);
    if (parts.isEmpty())
        return false;
    const QTextCharFormat format = parts.constFirst().format;
    if (format.property(RevisionFormat::TypeProperty).toInt() != type
        || format.property(RevisionFormat::IdProperty).toInt() != revisionId)
        return false;
    *author = format.property(RevisionFormat::AuthorProperty).toString();
    *date = format.property(RevisionFormat::DateProperty).toString();
    return true;
}

void insertDeletionParts(QTextDocument *document, int position, const QList<TextPart> &parts, int revisionId,
                         const QString &author, const QString &date) {
    QTextCursor cursor(document);
    cursor.setPosition(position);
    cursor.beginEditBlock();
    for (const TextPart &part : parts) {
        const int type = part.format.property(RevisionFormat::TypeProperty).toInt();
        if (type == RevisionFormat::Insertion)
            continue;
        QTextCharFormat format = part.format;
        if (type != RevisionFormat::Deletion)
            format = revisionFormat(format, RevisionFormat::Deletion, revisionId, author, date);
        cursor.insertText(part.text, format);
    }
    cursor.endEditBlock();
}

} // namespace

namespace {

QString keyFragment(const QString &text) {
    QString fragment;
    for (const QChar c : text)
        if (c.isLetterOrNumber())
            fragment += c.toLower();
    return fragment;
}

QString cleanCitationKey(const QString &key) {
    QString clean;
    bool dashed = false;
    for (const QChar c : key.trimmed()) {
        if (c.isLetterOrNumber() || c == '_' || c == '-' || c == ':') {
            clean += c;
            dashed = false;
        } else if (c.isSpace() && !clean.isEmpty() && !dashed) {
            clean += '-';
            dashed = true;
        }
    }
    while (clean.endsWith('-') || clean.endsWith(':'))
        clean.chop(1);
    return clean;
}

QString generatedCitationKey(const QString &author, const QString &title, const QString &year) {
    const QStringList names = author.split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts);
    QString key = keyFragment(names.isEmpty() ? QString() : names.constLast()) + keyFragment(year);
    if (key.isEmpty())
        key = keyFragment(title.section(QRegularExpression(QStringLiteral("\\s+")), 0, 0));
    return key.isEmpty() ? QStringLiteral("source") : key;
}

bool citationKeyCollision(QTextDocument *document, const QString &key, const QString &author, const QString &title, const QString &year) {
    for (QTextBlock block = document->begin(); block.isValid(); block = block.next()) {
        for (auto it = block.begin(); !it.atEnd(); ++it) {
            const QTextFragment fragment = it.fragment();
            if (!fragment.isValid())
                continue;
            const QTextCharFormat format = fragment.charFormat();
            if (format.objectType() == MediaFormat::AnnotationObjectType
                && format.property(MediaFormat::AnnotationKindProperty).toInt() == MediaFormat::CitationAnnotation
                && format.property(MediaFormat::AnnotationKeyProperty).toString() == key
                && (format.property(MediaFormat::AnnotationAuthorProperty).toString() != author
                    || format.property(MediaFormat::AnnotationTitleProperty).toString() != title
                    || format.property(MediaFormat::AnnotationDateProperty).toString() != year))
                return true;
        }
    }
    return false;
}

QString uniqueCitationKey(QTextDocument *document, QString key, const QString &author, const QString &title, const QString &year) {
    if (!citationKeyCollision(document, key, author, title, year))
        return key;
    const QString titlePart = keyFragment(title.section(QRegularExpression(QStringLiteral("\\s+")), 0, 0));
    const QString base = key + (titlePart.isEmpty() ? QString() : "-" + titlePart);
    QString candidate = base;
    for (int suffix = 2; citationKeyCollision(document, candidate, author, title, year); ++suffix)
        candidate = base + "-" + QString::number(suffix);
    return candidate;
}

} // namespace

Backend::Backend(QObject *parent) : QObject(parent) {
    m_document = new QTextDocument(this);
    m_document->setUndoRedoEnabled(true);
    m_document->setDefaultFont(QFont(QStringLiteral("Sans Serif"), 11.5));
    m_document->documentLayout()->registerHandler(MediaFormat::VideoObjectType, &m_videoObject);
    m_document->documentLayout()->registerHandler(MediaFormat::AnnotationObjectType, &m_annotationObject);

    connect(m_document, &QTextDocument::contentsChange, this, &Backend::handleContentsChange);
    connect(m_document, &QTextDocument::modificationChanged, this, [this](bool) { emit dirtyChanged(); });
    connect(m_document, &QTextDocument::contentsChanged, this, [this] {
        ++m_contentRevision;
        m_statsTimer.start();
        emit dirtyChanged();
    });
    connect(m_document, &QTextDocument::undoAvailable, this, [this](bool) { emit undoRedoChanged(); });
    connect(m_document, &QTextDocument::redoAvailable, this, [this](bool) { emit undoRedoChanged(); });
    resetTrackedSnapshot();

    m_statsTimer.setSingleShot(true);
    m_statsTimer.setInterval(120);
    connect(&m_statsTimer, &QTimer::timeout, this, &Backend::refreshStats);
}

QString Backend::fileName() const {
    return m_filePath.isEmpty() ? QStringLiteral("Untitled") : QFileInfo(m_filePath).fileName();
}

bool Backend::dirty() const {
    return m_document && m_document->isModified();
}

bool Backend::canUndo() const {
    return m_document && m_document->isUndoAvailable();
}

bool Backend::canRedo() const {
    return m_document && m_document->isRedoAvailable();
}

QString Backend::normalizedPath(const QString &pathOrUrl) {
    if (pathOrUrl.startsWith("file://"))
        return QUrl(pathOrUrl).toLocalFile();
    return pathOrUrl;
}

void Backend::resetTrackedSnapshot(bool mirrorCurrent) {
    m_trackedRawText = m_document->toRawText();
    m_insertionContinuationId = 0;
    m_insertionContinuationEnd = -1;
    m_deletionContinuationId = 0;
    m_deletionContinuationStart = -1;
    m_deletionContinuationEnd = -1;
    if (!mirrorCurrent || !m_revisionMirror) {
        std::unique_ptr<QTextDocument> mirror;
        if (m_trackChanges) {
            mirror.reset(m_document->clone());
            mirror->setUndoRedoEnabled(false);
        }
        m_revisionMirror = std::move(mirror);
    }
    refreshRevisionRanges();
}

QList<Backend::RevisionRange> Backend::scanRevisionRanges(int *maxId) const {
    QList<RevisionRange> ranges;
    int highestId = 0;
    for (QTextBlock block = m_document->begin(); block.isValid(); block = block.next()) {
        for (auto it = block.begin(); !it.atEnd(); ++it) {
            const QTextFragment fragment = it.fragment();
            if (!fragment.isValid())
                continue;
            const int type = fragment.charFormat().property(RevisionFormat::TypeProperty).toInt();
            if (type != RevisionFormat::Insertion && type != RevisionFormat::Deletion)
                continue;
            const QTextCharFormat format = fragment.charFormat();
            const int id = format.property(RevisionFormat::IdProperty).toInt();
            const QString author = format.property(RevisionFormat::AuthorProperty).toString();
            const QString date = format.property(RevisionFormat::DateProperty).toString();
            highestId = qMax(highestId, id);
            const int end = fragment.position() + fragment.length();
            if (!ranges.isEmpty() && ranges.last().type == type && ranges.last().id == id
                && ranges.last().author == author && ranges.last().date == date
                && ranges.last().end == fragment.position()) {
                ranges.last().end = end;
            } else {
                ranges.append({type, fragment.position(), end, id, author, date});
            }
        }
    }
    if (maxId)
        *maxId = highestId;
    return ranges;
}

void Backend::refreshRevisionRanges() {
    const int oldCount = m_revisionRanges.size();
    int highestId = 0;
    m_revisionRanges = scanRevisionRanges(&highestId);
    m_nextRevisionId = qMax(m_nextRevisionId, highestId + 1);
    if (m_revisionRanges.size() != oldCount)
        emit revisionCountChanged();
    refreshRevisionAtCursor();
}

bool Backend::revisionRangeAtCursor(RevisionRange *result) const {
    const int selectionStart = qMin(m_selectionStart, m_selectionEnd);
    const int selectionEnd = qMax(m_selectionStart, m_selectionEnd);
    for (const RevisionRange &range : m_revisionRanges) {
        const bool inSelection = selectionStart != selectionEnd && range.start < selectionEnd && range.end > selectionStart;
        const bool atCursor = m_cursorPosition >= range.start && m_cursorPosition <= range.end;
        if (inSelection || atCursor) {
            if (result)
                *result = range;
            return true;
        }
    }
    return false;
}

void Backend::refreshRevisionAtCursor() {
    const bool present = revisionRangeAtCursor(nullptr);
    if (m_revisionAtCursor == present)
        return;
    m_revisionAtCursor = present;
    emit revisionAtCursorChanged();
}

int Backend::uniformRevisionType(int position, int length) const {
    if (length <= 0)
        return 0;
    int covered = 0;
    int type = 0;
    const int end = position + length;
    for (const RevisionRange &range : m_revisionRanges) {
        const int overlapStart = qMax(position, range.start);
        const int overlapEnd = qMin(end, range.end);
        if (overlapStart >= overlapEnd)
            continue;
        if (type == 0)
            type = range.type;
        else if (type != range.type)
            return 0;
        covered += overlapEnd - overlapStart;
    }
    return covered == length ? type : 0;
}

void Backend::markInsertion(int position, int length, int revisionId, bool updateMirror,
                            const QString &continuedAuthor, const QString &continuedDate) {
    const QString author = continuedAuthor.isEmpty() ? revisionAuthor() : continuedAuthor;
    const QString date = continuedDate.isEmpty() ? revisionDate() : continuedDate;
    const QList<TextPart> parts = textPartsInRange(m_document, position, length);
    for (const TextPart &part : parts) {
        const QTextCharFormat format = revisionFormat(part.format, RevisionFormat::Insertion, revisionId, author, date);
        setFormatRange(m_document, part.position, part.length, format);
        if (updateMirror && m_revisionMirror)
            setFormatRange(m_revisionMirror.get(), part.position, part.length, format);
    }
}

void Backend::insertDeletion(int position, const QString &text, int revisionId,
                             const QString &continuedAuthor, const QString &continuedDate) {
    if (text.isEmpty())
        return;
    QTextCursor cursor(m_document);
    cursor.setPosition(position);
    QTextCharFormat base = cursor.charFormat();
    clearRevisionMarkup(&base);
    const QString author = continuedAuthor.isEmpty() ? revisionAuthor() : continuedAuthor;
    const QString date = continuedDate.isEmpty() ? revisionDate() : continuedDate;
    const QTextCharFormat format = revisionFormat(base, RevisionFormat::Deletion, revisionId, author, date);
    cursor.beginEditBlock();
    cursor.insertText(text, format);
    cursor.endEditBlock();
}

void Backend::reinsertTrackedDeletion(int position, const QString &text) {
    if (text.isEmpty())
        return;
    RevisionRange source;
    bool found = false;
    const int end = position + text.size();
    for (const RevisionRange &range : m_revisionRanges) {
        if (range.type == RevisionFormat::Deletion && range.start < end && range.end > position) {
            source = range;
            found = true;
            break;
        }
    }

    QTextCursor cursor(m_document);
    cursor.setPosition(position);
    QTextCharFormat base = cursor.charFormat();
    clearRevisionMarkup(&base);
    const int id = found && source.id > 0 ? source.id : m_nextRevisionId++;
    const QString author = found && !source.author.isEmpty() ? source.author : revisionAuthor();
    const QString date = found && !source.date.isEmpty() ? source.date : revisionDate();
    cursor.beginEditBlock();
    cursor.insertText(text, revisionFormat(base, RevisionFormat::Deletion, id, author, date));
    cursor.endEditBlock();
}

void Backend::handleContentsChange(int position, int charsRemoved, int charsAdded) {
    if (m_revisionMutation)
        return;
    const QString current = m_document->toRawText();
    if (!m_trackChanges) {
        m_insertionContinuationId = 0;
        m_deletionContinuationId = 0;
        m_trackedRawText = current;
        refreshRevisionRanges();
        return;
    }
    if (current == m_trackedRawText) {
        m_insertionContinuationId = 0;
        m_deletionContinuationId = 0;
        resetTrackedSnapshot();
        return;
    }

    const QString removed = m_trackedRawText.mid(position, charsRemoved);
    const QList<TextPart> removedParts = charsRemoved > 0 && m_revisionMirror
        ? textPartsInRange(m_revisionMirror.get(), position, charsRemoved)
        : QList<TextPart>();
    int removedPartLength = 0;
    int restoredLength = 0;
    bool hasRestorablePart = false;
    for (const TextPart &part : removedParts) {
        removedPartLength += part.length;
        if (part.format.property(RevisionFormat::TypeProperty).toInt() != RevisionFormat::Insertion) {
            restoredLength += part.length;
            hasRestorablePart = true;
        }
    }
    const bool completeRemovedParts = charsRemoved > 0 && removedPartLength == charsRemoved;
    bool mirrorInlineInsertion = false;
    if (charsRemoved == 0 && charsAdded > 0 && m_revisionMirror) {
        const QList<TextPart> addedParts = textPartsInRange(m_document, position, charsAdded);
        int addedPartLength = 0;
        for (const TextPart &part : addedParts)
            addedPartLength += part.length;
        if (addedPartLength == charsAdded) {
            insertTextParts(m_revisionMirror.get(), position, addedParts);
            mirrorInlineInsertion = true;
        }
    }

    const int removedType = uniformRevisionType(position, charsRemoved);
    const bool createsDeletion = charsRemoved > 0
        && (completeRemovedParts ? hasRestorablePart : removedType == 0);
    if (!completeRemovedParts && removedType == 0)
        restoredLength = removed.size();
    const bool hadSelection = m_selectionStart != m_selectionEnd;
    int cursorPlacement = -1;
    if (charsRemoved > 0 && charsAdded == 0 && createsDeletion)
        cursorPlacement = hadSelection || m_cursorPosition > position ? position : position + restoredLength;

    QString changeAuthor = revisionAuthor();
    QString changeDate = revisionDate();
    int revisionId = 0;
    if (charsAdded > 0 && charsRemoved == 0) {
        if (m_insertionContinuationId && position == m_insertionContinuationEnd
            && revisionStampAt(m_document, position - 1, RevisionFormat::Insertion,
                               m_insertionContinuationId, &changeAuthor, &changeDate))
            revisionId = m_insertionContinuationId;
    } else if (charsRemoved > 0 && charsAdded == 0 && removedType == 0 && !hadSelection) {
        const int probe = position == m_deletionContinuationEnd ? position - 1 : position;
        if (m_deletionContinuationId
            && (position == m_deletionContinuationEnd || position + charsRemoved == m_deletionContinuationStart)
            && revisionStampAt(m_document, probe, RevisionFormat::Deletion,
                               m_deletionContinuationId, &changeAuthor, &changeDate))
            revisionId = m_deletionContinuationId;
    }
    if (!revisionId)
        revisionId = m_nextRevisionId++;

    m_revisionMutation = true;
    if (charsAdded > 0)
        markInsertion(position, charsAdded, revisionId, mirrorInlineInsertion, changeAuthor, changeDate);
    if (charsRemoved > 0) {
        if (completeRemovedParts) {
            if (hasRestorablePart)
                insertDeletionParts(m_document, position, removedParts, revisionId, changeAuthor, changeDate);
        } else if (removedType == 0) {
            insertDeletion(position, removed, revisionId, changeAuthor, changeDate);
        } else if (removedType == RevisionFormat::Deletion) {
            reinsertTrackedDeletion(position, removed);
        }
    }
    m_revisionMutation = false;
    resetTrackedSnapshot(mirrorInlineInsertion);

    if (charsAdded > 0 && charsRemoved == 0) {
        m_insertionContinuationId = revisionId;
        m_insertionContinuationEnd = position + charsAdded;
    } else {
        m_insertionContinuationId = 0;
        m_insertionContinuationEnd = -1;
    }
    if (charsRemoved > 0 && charsAdded == 0 && createsDeletion) {
        m_deletionContinuationId = 0;
        for (const RevisionRange &range : m_revisionRanges) {
            if (range.type == RevisionFormat::Deletion && range.start < position + restoredLength && range.end > position) {
                m_deletionContinuationId = range.id;
                m_deletionContinuationStart = range.start;
                m_deletionContinuationEnd = range.end;
                break;
            }
        }
    } else {
        m_deletionContinuationId = 0;
        m_deletionContinuationStart = -1;
        m_deletionContinuationEnd = -1;
    }
    if (cursorPlacement >= 0) {
        m_cursorPosition = cursorPlacement;
        m_selectionStart = cursorPlacement;
        m_selectionEnd = cursorPlacement;
        emit cursorSelectionRequested(cursorPlacement, cursorPlacement);
    }
}

void Backend::setTrackChanges(bool enabled) {
    if (m_trackChanges == enabled)
        return;
    m_trackChanges = enabled;
    resetTrackedSnapshot();
    emit trackChangesChanged();
}

bool Backend::applyRevision(const RevisionRange &range, bool accept) {
    if (range.end <= range.start)
        return false;
    const bool removeText = (range.type == RevisionFormat::Insertion && !accept)
        || (range.type == RevisionFormat::Deletion && accept);
    m_revisionMutation = true;
    if (removeText) {
        QTextCursor cursor(m_document);
        cursor.setPosition(range.start);
        cursor.setPosition(range.end, QTextCursor::KeepAnchor);
        cursor.removeSelectedText();
    } else {
        const QList<TextPart> parts = textPartsInRange(m_document, range.start, range.end - range.start);
        for (const TextPart &part : parts) {
            QTextCharFormat format = part.format;
            clearRevisionMarkup(&format);
            setFormatRange(m_document, part.position, part.length, format);
        }
    }
    m_revisionMutation = false;
    resetTrackedSnapshot();
    return true;
}

bool Backend::applyRevisionAtCursor(bool accept) {
    RevisionRange hit;
    if (!revisionRangeAtCursor(&hit))
        return false;
    const QList<RevisionRange> ranges = m_revisionRanges;
    int index = -1;
    for (int i = 0; i < ranges.size(); ++i) {
        if (ranges.at(i).type == hit.type && ranges.at(i).start == hit.start && ranges.at(i).end == hit.end) {
            index = i;
            break;
        }
    }
    if (index < 0)
        return false;
    bool applied = false;
    for (int i = ranges.size() - 1; i >= 0; --i) {
        if ((hit.id > 0 && ranges.at(i).id == hit.id) || i == index)
            applied = applyRevision(ranges.at(i), accept) || applied;
    }
    return applied;
}

int Backend::applyAllRevisions(bool accept) {
    const QList<RevisionRange> ranges = m_revisionRanges;
    int count = 0;
    for (int i = ranges.size() - 1; i >= 0; --i)
        count += applyRevision(ranges.at(i), accept) ? 1 : 0;
    return count;
}

bool Backend::acceptChangeAtCursor() {
    const bool applied = applyRevisionAtCursor(true);
    if (applied)
        setStatus(tr("Change accepted"));
    return applied;
}

bool Backend::rejectChangeAtCursor() {
    const bool applied = applyRevisionAtCursor(false);
    if (applied)
        setStatus(tr("Change rejected"));
    return applied;
}

int Backend::acceptAllChanges() {
    const int count = applyAllRevisions(true);
    if (count)
        setStatus(tr("Changes accepted"));
    return count;
}

int Backend::rejectAllChanges() {
    const int count = applyAllRevisions(false);
    if (count)
        setStatus(tr("Changes rejected"));
    return count;
}

void Backend::attachDocument(QObject *quickDocument) {
    if (auto *quick = qobject_cast<QQuickTextDocument *>(quickDocument))
        quick->setTextDocument(m_document);
    refreshStats();
    refreshFormat();
}

void Backend::newDocument() {
    m_revisionMutation = true;
    m_document->clear();
    m_document->clearUndoRedoStacks();
    m_document->setModified(false);
    m_revisionMutation = false;
    resetTrackedSnapshot();
    m_imageIndex = 1;
    setFilePath({});
    setStatus(tr("New document"));
    refreshStats();
    refreshFormat();
}

void Backend::setFilePath(const QString &path) {
    if (m_filePath == path)
        return;
    m_filePath = path;
    emit fileChanged();
}

void Backend::setStatus(const QString &message, bool error) {
    m_statusMessage = message;
    m_errorIsVisible = error;
    emit statusChanged();
}

void Backend::clearStatus() {
    if (m_statusMessage.isEmpty())
        return;
    m_statusMessage.clear();
    m_errorIsVisible = false;
    emit statusChanged();
}

void Backend::beginJob() {
    ++m_busyJobs;
    if (!m_busy) {
        m_busy = true;
        emit busyChanged();
    }
}

void Backend::finishJob() {
    m_busyJobs = qMax(0, m_busyJobs - 1);
    if (m_busy && m_busyJobs == 0) {
        m_busy = false;
        emit busyChanged();
    }
}

void Backend::applyLoadedDocument(const QString &path, const DocumentIO::LoadedDocument &loaded) {
    m_revisionMutation = true;
    m_document->clear();
    for (auto it = loaded.images.constBegin(); it != loaded.images.constEnd(); ++it)
        m_document->addResource(QTextDocument::ImageResource, QUrl(it.key()), it.value());
    m_document->setBaseUrl(QUrl::fromLocalFile(QFileInfo(path).absolutePath() + "/"));
    if (loaded.plain)
        m_document->setPlainText(loaded.plainText);
    else if (loaded.markdown)
        m_document->setMarkdown(loaded.plainText);
    else {
        m_document->setHtml(loaded.html);
        DocumentIO::materializeEmbeddedVideos(m_document, loaded);
        MediaFormat::restoreAnnotationObjects(m_document);
        RevisionFormat::restoreRevisionRanges(m_document);
    }
    m_document->clearUndoRedoStacks();
    m_document->setModified(false);
    m_revisionMutation = false;
    resetTrackedSnapshot();
    m_contentRevision = 0;
    setFilePath(QFileInfo(path).absoluteFilePath());
    setStatus(tr("Opened"));
    refreshStats();
    refreshFormat();
}

bool Backend::openDocument(const QString &pathOrUrl) {
    if (m_busy) {
        setStatus(tr("Wait for the current document operation"), true);
        return false;
    }
    const QString path = normalizedPath(pathOrUrl);
    struct Result {
        DocumentIO::LoadedDocument loaded;
        QString error;
        bool ok = false;
    };
    auto result = std::make_shared<Result>();
    beginJob();
    setStatus(tr("Opening…"));
    QThread *worker = QThread::create([path, result] {
        result->ok = DocumentIO::readDocument(path, &result->loaded, &result->error);
    });
    connect(worker, &QThread::finished, this, [this, worker, result, path] {
        worker->deleteLater();
        finishJob();
        if (!result->ok) {
            setStatus(result->error, true);
            return;
        }
        applyLoadedDocument(path, result->loaded);
    });
    worker->start();
    return true;
}

bool Backend::saveDocument(const QString &pathOrUrl) {
    if (m_busy) {
        setStatus(tr("Wait for the current document operation"), true);
        return false;
    }
    QString path = normalizedPath(pathOrUrl);
    if (path.isEmpty())
        path = m_filePath;
    if (path.isEmpty()) {
        setStatus(tr("Choose where to save the document"), true);
        return false;
    }

    QTextDocument *copy = m_document->clone();
    const int savedRevision = m_contentRevision;
    struct Result {
        QString error;
        bool ok = false;
    };
    auto result = std::make_shared<Result>();
    beginJob();
    setStatus(tr("Saving…"));
    QThread *worker = QThread::create([copy, path, result] {
        result->ok = DocumentIO::writeDocument(copy, path, &result->error);
        delete copy;
    });
    connect(worker, &QThread::finished, this, [this, worker, result, path, savedRevision] {
        worker->deleteLater();
        finishJob();
        if (!result->ok) {
            setStatus(result->error, true);
            return;
        }
        if (m_contentRevision == savedRevision)
            m_document->setModified(false);
        setFilePath(QFileInfo(path).absoluteFilePath());
        setStatus(tr("Saved"));
    });
    worker->start();
    return true;
}

bool Backend::exportPdf(const QString &pathOrUrl) {
    if (m_busy) {
        setStatus(tr("Wait for the current document operation"), true);
        return false;
    }
    const QString path = normalizedPath(pathOrUrl);
    if (path.isEmpty()) {
        setStatus(tr("Choose where to export the PDF"), true);
        return false;
    }
    QTextDocument *copy = m_document->clone();
    struct Result {
        QString error;
        bool ok = false;
    };
    auto result = std::make_shared<Result>();
    beginJob();
    setStatus(tr("Exporting PDF…"));
    QThread *worker = QThread::create([copy, path, result] {
        VideoObject videoObject;
        AnnotationObject annotationObject;
        result->ok = DocumentIO::exportPdf(copy, path, MediaFormat::VideoObjectType, &videoObject, MediaFormat::AnnotationObjectType, &annotationObject, &result->error);
        delete copy;
    });
    connect(worker, &QThread::finished, this, [this, worker, result] {
        worker->deleteLater();
        finishJob();
        if (!result->ok) {
            setStatus(result->error, true);
            return;
        }
        setStatus(tr("PDF exported"));
    });
    worker->start();
    return true;
}

bool Backend::mailMerge(const QString &csvPathOrUrl, const QString &outputDirectoryOrUrl) {
    if (m_busy) {
        setStatus(tr("Wait for the current document operation"), true);
        return false;
    }
    const QString csvPath = normalizedPath(csvPathOrUrl);
    const QString outputDirectory = normalizedPath(outputDirectoryOrUrl);
    if (csvPath.isEmpty() || outputDirectory.isEmpty()) {
        setStatus(tr("Choose the CSV data and output folder"), true);
        return false;
    }

    QTextDocument *copy = m_document->clone();
    struct Result {
        MailMerge::Result merge;
        QString error;
        bool ok = false;
    };
    auto result = std::make_shared<Result>();
    beginJob();
    setStatus(tr("Merging documents…"));
    QThread *worker = QThread::create([copy, csvPath, outputDirectory, result] {
        result->ok = MailMerge::mergeDocuments(copy, csvPath, outputDirectory, QStringLiteral("docx"), {}, &result->merge, &result->error);
        delete copy;
    });
    connect(worker, &QThread::finished, this, [this, worker, result] {
        worker->deleteLater();
        finishJob();
        if (!result->ok) {
            setStatus(result->error, true);
            return;
        }
        setStatus(tr("Mail merge completed"));
    });
    worker->start();
    return true;
}

bool Backend::printDocument() {
    QPrinter printer(QPrinter::HighResolution);
    printer.setDocName(QFileInfo(m_filePath).completeBaseName().isEmpty() ? tr("Untitled") : QFileInfo(m_filePath).completeBaseName());
    QPrintDialog dialog(&printer);
    dialog.setWindowTitle(tr("Print document"));
    if (dialog.exec() != QDialog::Accepted)
        return false;

    QTextDocument *copy = m_document->clone();
    copy->documentLayout()->registerHandler(MediaFormat::VideoObjectType, &m_videoObject);
    copy->documentLayout()->registerHandler(MediaFormat::AnnotationObjectType, &m_annotationObject);
    copy->print(&printer);
    delete copy;
    setStatus(tr("Sent to printer"));
    return true;
}

QTextCursor Backend::selectionCursor() const {
    QTextCursor cursor(m_document);
    int start = qBound(0, m_selectionStart, m_document->characterCount() - 1);
    int end = qBound(0, m_selectionEnd, m_document->characterCount() - 1);
    if (start == end) {
        cursor.setPosition(qBound(0, m_cursorPosition, m_document->characterCount() - 1));
        return cursor;
    }
    cursor.setPosition(start);
    cursor.setPosition(end, QTextCursor::KeepAnchor);
    return cursor;
}

void Backend::updateCursor(int position, int selectionStart, int selectionEnd) {
    m_cursorPosition = position;
    m_selectionStart = selectionStart;
    m_selectionEnd = selectionEnd;
    if (m_insertionContinuationId && position != m_insertionContinuationEnd) {
        m_insertionContinuationId = 0;
        m_insertionContinuationEnd = -1;
    }
    if (m_deletionContinuationId && position != m_deletionContinuationStart && position != m_deletionContinuationEnd) {
        m_deletionContinuationId = 0;
        m_deletionContinuationStart = -1;
        m_deletionContinuationEnd = -1;
    }
    refreshRevisionAtCursor();
    refreshFormat();
}

void Backend::undo() {
    m_revisionMutation = true;
    m_document->undo();
    m_revisionMutation = false;
    resetTrackedSnapshot();
    refreshFormat();
}

void Backend::redo() {
    m_revisionMutation = true;
    m_document->redo();
    m_revisionMutation = false;
    resetTrackedSnapshot();
    refreshFormat();
}

void Backend::mergeCharFormat(const QTextCharFormat &format) {
    QTextCursor cursor = selectionCursor();
    cursor.mergeCharFormat(format);
    refreshFormat();
}

void Backend::toggleBold() {
    QTextCharFormat format;
    format.setFontWeight(m_bold ? QFont::Normal : QFont::Bold);
    mergeCharFormat(format);
}

void Backend::toggleItalic() {
    QTextCharFormat format;
    format.setFontItalic(!m_italic);
    mergeCharFormat(format);
}

void Backend::toggleUnderline() {
    QTextCharFormat format;
    format.setFontUnderline(!m_underline);
    mergeCharFormat(format);
}

void Backend::toggleStrikeOut() {
    QTextCharFormat format;
    format.setFontStrikeOut(!m_strikeOut);
    mergeCharFormat(format);
}

void Backend::setFontFamily(const QString &family) {
    if (family.isEmpty())
        return;
    QTextCharFormat format;
    format.setFontFamilies({family});
    mergeCharFormat(format);
}

void Backend::setFontPointSize(double points) {
    if (points <= 0)
        return;
    QTextCharFormat format;
    format.setFontPointSize(points);
    mergeCharFormat(format);
}

void Backend::setAlignment(int alignment) {
    QTextBlockFormat format;
    if (alignment == 1)
        format.setAlignment(Qt::AlignHCenter);
    else if (alignment == 2)
        format.setAlignment(Qt::AlignRight);
    else if (alignment == 3)
        format.setAlignment(Qt::AlignJustify);
    else
        format.setAlignment(Qt::AlignLeft);
    selectionCursor().mergeBlockFormat(format);
    refreshFormat();
}

QList<QTextBlock> Backend::selectedBlocks() const {
    QList<QTextBlock> blocks;
    QTextCursor cursor = selectionCursor();
    const int start = cursor.hasSelection() ? cursor.selectionStart() : cursor.position();
    const int end = cursor.hasSelection() ? cursor.selectionEnd() : cursor.position();
    QTextBlock block = m_document->findBlock(start);
    const QTextBlock last = m_document->findBlock(qMax(start, end - 1));
    while (block.isValid()) {
        blocks << block;
        if (block == last)
            break;
        block = block.next();
    }
    return blocks;
}

void Backend::applyStyle(int headingLevel) {
    headingLevel = qBound(0, headingLevel, 3);
    QTextCursor cursor = selectionCursor();
    cursor.beginEditBlock();

    QTextBlockFormat blockFormat;
    blockFormat.setHeadingLevel(headingLevel);
    blockFormat.setTopMargin(headingLevel == 0 ? 0 : headingLevel == 1 ? 14 : headingLevel == 2 ? 10 : 8);
    blockFormat.setBottomMargin(headingLevel == 0 ? 8 : 5);
    cursor.mergeBlockFormat(blockFormat);

    QTextCharFormat charFormat;
    charFormat.setFontPointSize(headingLevel == 0 ? 11.5 : headingLevel == 1 ? 24 : headingLevel == 2 ? 18 : 14.5);
    charFormat.setFontWeight(headingLevel == 0 ? QFont::Normal : QFont::DemiBold);

    const QList<QTextBlock> blocks = selectedBlocks();
    for (const QTextBlock &block : blocks) {
        QTextCursor blockCursor(m_document);
        blockCursor.setPosition(block.position());
        blockCursor.setPosition(block.position() + qMax(0, block.length() - 1), QTextCursor::KeepAnchor);
        blockCursor.mergeCharFormat(charFormat);
    }
    cursor.endEditBlock();
    refreshFormat();
}

void Backend::toggleList(bool ordered) {
    QTextCursor cursor = selectionCursor();
    const QList<QTextBlock> blocks = selectedBlocks();
    const bool already = blocks.constFirst().textList()
        && ((blocks.constFirst().textList()->format().style() == QTextListFormat::ListDecimal) == ordered);

    if (already) {
        cursor.beginEditBlock();
        for (const QTextBlock &block : blocks)
            if (block.textList())
                block.textList()->remove(block);
        cursor.endEditBlock();
    } else {
        QTextListFormat format;
        format.setStyle(ordered ? QTextListFormat::ListDecimal : QTextListFormat::ListDisc);
        cursor.createList(format);
    }
    refreshFormat();
}

void Backend::indent(bool increase) {
    QTextCursor cursor = selectionCursor();
    cursor.beginEditBlock();
    for (const QTextBlock &block : selectedBlocks()) {
        QTextCursor blockCursor(block);
        if (QTextList *list = block.textList()) {
            const int current = qMax(1, list->format().indent());
            if (!increase && current == 1) {
                list->remove(block);
                continue;
            }
            QTextListFormat listFormat = list->format();
            listFormat.setIndent(qMax(1, current + (increase ? 1 : -1)));
            blockCursor.createList(listFormat);
            continue;
        }
        QTextBlockFormat format = block.blockFormat();
        format.setIndent(qMax(0, format.indent() + (increase ? 1 : -1)));
        blockCursor.setBlockFormat(format);
    }
    cursor.endEditBlock();
    refreshFormat();
}

void Backend::setTextColor(const QColor &color) {
    QTextCharFormat format;
    format.setForeground(QBrush(color));
    mergeCharFormat(format);
}

void Backend::setHighlightColor(const QColor &color) {
    QTextCharFormat format;
    format.setBackground(QBrush(color));
    mergeCharFormat(format);
}

void Backend::clearFormatting() {
    QTextCursor cursor = selectionCursor();
    cursor.beginEditBlock();
    QTextCharFormat plain;
    plain.setFontFamilies({QStringLiteral("Sans Serif")});
    plain.setFontPointSize(11.5);
    plain.setFontWeight(QFont::Normal);
    plain.setFontItalic(false);
    plain.setFontUnderline(false);
    plain.setFontStrikeOut(false);
    plain.setForeground(QBrush(QColor("#17202a")));
    plain.clearBackground();
    cursor.mergeCharFormat(plain);
    QTextBlockFormat block;
    block.setHeadingLevel(0);
    block.setAlignment(Qt::AlignLeft);
    block.setIndent(0);
    cursor.mergeBlockFormat(block);
    cursor.endEditBlock();
    refreshFormat();
}


void Backend::toggleSuperscript() {
    QTextCharFormat format;
    format.setVerticalAlignment(m_superscript ? QTextCharFormat::AlignNormal : QTextCharFormat::AlignSuperScript);
    mergeCharFormat(format);
}

void Backend::toggleSubscript() {
    QTextCharFormat format;
    format.setVerticalAlignment(m_subscript ? QTextCharFormat::AlignNormal : QTextCharFormat::AlignSubScript);
    mergeCharFormat(format);
}

void Backend::setLineSpacing(double percent) {
    if (percent <= 0)
        return;
    QTextBlockFormat format;
    format.setLineHeight(percent, QTextBlockFormat::ProportionalHeight);
    selectionCursor().mergeBlockFormat(format);
    refreshFormat();
}

void Backend::setParagraphSpacing(double beforePoints, double afterPoints) {
    QTextBlockFormat format;
    format.setTopMargin(qMax(0.0, beforePoints));
    format.setBottomMargin(qMax(0.0, afterPoints));
    selectionCursor().mergeBlockFormat(format);
    refreshFormat();
}

void Backend::transformSelectionCase(bool uppercase) {
    QTextCursor cursor = selectionCursor();
    if (!cursor.hasSelection())
        return;
    const QString transformed = uppercase ? cursor.selectedText().toUpper() : cursor.selectedText().toLower();
    cursor.insertText(transformed);
    emit cursorSelectionRequested(cursor.selectionStart(), cursor.selectionEnd());
    refreshFormat();
}

void Backend::insertTable(int rows, int columns) {
    rows = qBound(1, rows, 40);
    columns = qBound(1, columns, 12);
    QTextCursor cursor(m_document);
    cursor.setPosition(qBound(0, m_cursorPosition, m_document->characterCount() - 1));
    QTextTableFormat format;
    format.setWidth(QTextLength(QTextLength::PercentageLength, 100));
    format.setCellPadding(7);
    format.setCellSpacing(0);
    format.setBorder(0.75);
    format.setBorderBrush(QBrush(QColor("#9ca3af")));
    cursor.insertTable(rows, columns, format);
    setStatus(tr("Table inserted"));
}

void Backend::insertTableRow(bool before) {
    QTextCursor cursor = selectionCursor();
    if (QTextTable *table = cursor.currentTable()) {
        const int row = table->cellAt(cursor).row();
        table->insertRows(before ? row : row + 1, 1);
    }
}

void Backend::insertTableColumn(bool before) {
    QTextCursor cursor = selectionCursor();
    if (QTextTable *table = cursor.currentTable()) {
        const int column = table->cellAt(cursor).column();
        table->insertColumns(before ? column : column + 1, 1);
    }
}

void Backend::removeTableRow() {
    QTextCursor cursor = selectionCursor();
    if (QTextTable *table = cursor.currentTable()) {
        if (table->rows() > 1)
            table->removeRows(table->cellAt(cursor).row(), 1);
    }
}

void Backend::removeTableColumn() {
    QTextCursor cursor = selectionCursor();
    if (QTextTable *table = cursor.currentTable()) {
        if (table->columns() > 1)
            table->removeColumns(table->cellAt(cursor).column(), 1);
    }
}

void Backend::insertHyperlink(const QString &text, const QString &url) {
    QString target = url.trimmed();
    if (target.isEmpty())
        return;
    if (!target.contains("://") && !target.startsWith("mailto:"))
        target.prepend("https://");

    QTextCursor cursor = selectionCursor();
    QTextCharFormat format;
    format.setAnchor(true);
    format.setAnchorHref(target);
    format.setForeground(QBrush(QColor("#2563eb")));
    format.setFontUnderline(true);
    if (cursor.hasSelection()) {
        cursor.mergeCharFormat(format);
    } else {
        cursor.insertText(text.trimmed().isEmpty() ? target : text, format);
    }
    setStatus(tr("Link inserted"));
    refreshFormat();
}

void Backend::removeHyperlink() {
    QTextCharFormat format;
    format.setAnchor(false);
    format.setAnchorHref(QString());
    format.setForeground(QBrush(QColor("#18212f")));
    format.setFontUnderline(false);
    mergeCharFormat(format);
}

void Backend::insertPageBreak() {
    QTextCursor cursor(m_document);
    cursor.setPosition(qBound(0, m_cursorPosition, m_document->characterCount() - 1));
    QTextBlockFormat format;
    format.setPageBreakPolicy(QTextFormat::PageBreak_AlwaysBefore);
    if (cursor.block().text().isEmpty())
        cursor.setBlockFormat(format);
    else
        cursor.insertBlock(format);
    setStatus(tr("Page break inserted"));
}

void Backend::insertText(const QString &text) {
    if (text.isEmpty())
        return;
    QTextCursor cursor = selectionCursor();
    cursor.insertText(text);
    m_cursorPosition = cursor.position();
    emit cursorSelectionRequested(m_cursorPosition, m_cursorPosition);
}

void Backend::insertDateTime(bool includeTime) {
    QTextCursor cursor(m_document);
    cursor.setPosition(qBound(0, m_cursorPosition, m_document->characterCount() - 1));
    const QDateTime now = QDateTime::currentDateTime();
    const QString text = includeTime
        ? QLocale().toString(now, QLocale::ShortFormat)
        : QLocale().toString(now.date(), QLocale::LongFormat);
    cursor.insertText(text);
}

bool Backend::findInDirection(const QString &needle, bool backward, bool caseSensitive) {
    if (needle.isEmpty())
        return false;
    QTextDocument::FindFlags flags;
    if (backward)
        flags |= QTextDocument::FindBackward;
    if (caseSensitive)
        flags |= QTextDocument::FindCaseSensitively;

    int from = backward ? qMin(m_selectionStart, m_cursorPosition) : qMax(m_selectionEnd, m_cursorPosition);
    QTextCursor found = m_document->find(needle, from, flags);
    if (found.isNull()) {
        QTextCursor wrap(m_document);
        wrap.setPosition(backward ? m_document->characterCount() - 1 : 0);
        found = m_document->find(needle, wrap, flags);
    }
    if (found.isNull())
        return false;

    m_cursorPosition = found.position();
    m_selectionStart = found.selectionStart();
    m_selectionEnd = found.selectionEnd();
    emit cursorSelectionRequested(found.selectionStart(), found.selectionEnd());
    refreshFormat();
    return true;
}

bool Backend::findNext(const QString &needle, bool caseSensitive) {
    return findInDirection(needle, false, caseSensitive);
}

bool Backend::findPrevious(const QString &needle, bool caseSensitive) {
    return findInDirection(needle, true, caseSensitive);
}

bool Backend::replaceCurrent(const QString &needle, const QString &replacement, bool caseSensitive) {
    QTextCursor cursor = selectionCursor();
    if (!cursor.hasSelection())
        return findNext(needle, caseSensitive);
    const Qt::CaseSensitivity sensitivity = caseSensitive ? Qt::CaseSensitive : Qt::CaseInsensitive;
    if (cursor.selectedText().compare(needle, sensitivity) != 0)
        return findNext(needle, caseSensitive);
    const int start = cursor.selectionStart();
    const int removedLength = cursor.selectedText().size();
    const int removedType = uniformRevisionType(start, removedLength);
    int restoredLength = 0;
    int coveredLength = 0;
    if (m_revisionMirror) {
        const QList<TextPart> removedParts = textPartsInRange(m_revisionMirror.get(), start, removedLength);
        for (const TextPart &part : removedParts) {
            coveredLength += part.length;
            if (part.format.property(RevisionFormat::TypeProperty).toInt() != RevisionFormat::Insertion)
                restoredLength += part.length;
        }
    }
    cursor.insertText(replacement);
    int revisionShift = 0;
    if (m_trackChanges) {
        if (coveredLength == removedLength)
            revisionShift = restoredLength;
        else if (removedType == 0 || removedType == RevisionFormat::Deletion)
            revisionShift = removedLength;
    }
    emit cursorSelectionRequested(start + revisionShift, start + revisionShift + replacement.size());
    refreshFormat();
    return true;
}

int Backend::replaceAll(const QString &needle, const QString &replacement, bool caseSensitive) {
    if (needle.isEmpty())
        return 0;
    QTextDocument::FindFlags flags;
    if (caseSensitive)
        flags |= QTextDocument::FindCaseSensitively;
    QTextCursor position(m_document);
    position.setPosition(0);
    int count = 0;
    m_revisionMutation = true;
    position.beginEditBlock();
    while (true) {
        QTextCursor found = m_document->find(needle, position, flags);
        if (found.isNull())
            break;
        found.insertText(replacement);
        ++count;
        position = found;
        position.clearSelection();
    }
    position.endEditBlock();
    m_revisionMutation = false;
    resetTrackedSnapshot();
    refreshStats();
    refreshFormat();
    return count;
}

void Backend::insertImageData(const QImage &image, const QString &sourceName) {
    if (image.isNull())
        return;
    const QString name = QStringLiteral("ixel-image-%1").arg(m_imageIndex++);
    m_document->addResource(QTextDocument::ImageResource, QUrl(name), image);

    double width = image.width();
    double height = image.height();
    const double maximumWidth = 620.0;
    if (width > maximumWidth) {
        height *= maximumWidth / width;
        width = maximumWidth;
    }

    QTextImageFormat format;
    format.setName(name);
    format.setWidth(width);
    format.setHeight(height);
    if (!sourceName.isEmpty())
        format.setProperty(QTextFormat::ImageAltText, QFileInfo(sourceName).fileName());
    QTextCursor cursor(m_document);
    cursor.setPosition(qBound(0, m_cursorPosition, m_document->characterCount() - 1));
    cursor.insertImage(format);
    setStatus(tr("Image inserted"));
}

bool Backend::insertImage(const QString &pathOrUrl) {
    const QString path = normalizedPath(pathOrUrl);
    QImageReader reader(path);
    reader.setAutoTransform(true);
    const QImage image = reader.read();
    if (image.isNull()) {
        setStatus(tr("The image could not be read"), true);
        return false;
    }
    insertImageData(image, path);
    return true;
}

bool Backend::insertVideo(const QString &pathOrUrl) {
    const QString path = normalizedPath(pathOrUrl);
    if (!QFileInfo::exists(path)) {
        setStatus(tr("The video file could not be found"), true);
        return false;
    }

    QTextCharFormat format;
    format.setObjectType(MediaFormat::VideoObjectType);
    format.setProperty(MediaFormat::VideoPathProperty, QFileInfo(path).absoluteFilePath());
    format.setProperty(MediaFormat::VideoTitleProperty, QFileInfo(path).fileName());
    format.setProperty(MediaFormat::MediaWidthProperty, 480.0);
    format.setProperty(MediaFormat::MediaHeightProperty, 270.0);

    QTextCursor cursor(m_document);
    cursor.setPosition(qBound(0, m_cursorPosition, m_document->characterCount() - 1));
    cursor.insertText(QString(QChar(MediaFormat::ObjectReplacement)), format);
    setStatus(tr("Video inserted"));
    return true;
}

int Backend::nextAnnotationId(int kind) const {
    int highest = 0;
    for (QTextBlock block = m_document->begin(); block.isValid(); block = block.next()) {
        for (auto it = block.begin(); !it.atEnd(); ++it) {
            const QTextFragment fragment = it.fragment();
            if (!fragment.isValid() || fragment.charFormat().objectType() != MediaFormat::AnnotationObjectType)
                continue;
            const MediaFormat::Annotation annotation = MediaFormat::annotationFromFormat(fragment.charFormat());
            if (annotation.kind == kind)
                highest = qMax(highest, annotation.id);
        }
    }
    return highest + 1;
}

void Backend::insertAnnotationObject(const MediaFormat::Annotation &annotation) {
    QTextCursor cursor = selectionCursor();
    cursor.setPosition(cursor.hasSelection() ? cursor.selectionEnd() : cursor.position());
    cursor.insertText(QString(QChar(MediaFormat::ObjectReplacement)), MediaFormat::annotationFormat(annotation));
    m_cursorPosition = cursor.position();
    m_selectionStart = m_cursorPosition;
    m_selectionEnd = m_cursorPosition;
    emit cursorSelectionRequested(m_cursorPosition, m_cursorPosition);
    refreshFormat();
}

bool Backend::insertComment(const QString &text, const QString &author) {
    const QString trimmed = text.trimmed();
    if (trimmed.isEmpty()) {
        setStatus(tr("Enter comment text"), true);
        return false;
    }
    QTextCursor selection = selectionCursor();
    MediaFormat::Annotation annotation;
    annotation.kind = MediaFormat::CommentAnnotation;
    annotation.id = nextAnnotationId(annotation.kind);
    annotation.text = trimmed;
    annotation.author = author.trimmed();
    annotation.date = QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
    if (selection.hasSelection())
        annotation.key = selection.selectedText();
    insertAnnotationObject(annotation);
    setStatus(tr("Comment inserted"));
    return true;
}

bool Backend::insertFootnote(const QString &text) {
    const QString trimmed = text.trimmed();
    if (trimmed.isEmpty()) {
        setStatus(tr("Enter footnote text"), true);
        return false;
    }
    MediaFormat::Annotation annotation;
    annotation.kind = MediaFormat::FootnoteAnnotation;
    annotation.id = nextAnnotationId(annotation.kind);
    annotation.text = trimmed;
    insertAnnotationObject(annotation);
    setStatus(tr("Footnote inserted"));
    return true;
}

bool Backend::insertEndnote(const QString &text) {
    const QString trimmed = text.trimmed();
    if (trimmed.isEmpty()) {
        setStatus(tr("Enter endnote text"), true);
        return false;
    }
    MediaFormat::Annotation annotation;
    annotation.kind = MediaFormat::EndnoteAnnotation;
    annotation.id = nextAnnotationId(annotation.kind);
    annotation.text = trimmed;
    insertAnnotationObject(annotation);
    setStatus(tr("Endnote inserted"));
    return true;
}

bool Backend::insertCitation(const QString &author, const QString &title, const QString &year, const QString &key) {
    const QString cleanAuthor = author.trimmed();
    const QString cleanTitle = title.trimmed();
    const QString cleanYear = year.trimmed();
    if (cleanAuthor.isEmpty() || cleanTitle.isEmpty() || cleanYear.isEmpty()) {
        setStatus(tr("A citation needs an author, title, and year"), true);
        return false;
    }

    MediaFormat::Annotation citation;
    citation.kind = MediaFormat::CitationAnnotation;
    citation.id = 0;
    citation.author = cleanAuthor;
    citation.title = cleanTitle;
    citation.date = cleanYear;
    citation.key = cleanCitationKey(key);
    if (citation.key.isEmpty())
        citation.key = generatedCitationKey(cleanAuthor, cleanTitle, cleanYear);
    citation.key = uniqueCitationKey(m_document, citation.key, cleanAuthor, cleanTitle, cleanYear);
    citation.text = QStringLiteral("(%1, %2)").arg(cleanAuthor, cleanYear);
    insertAnnotationObject(citation);
    setStatus(tr("Citation inserted"));
    return true;
}

bool Backend::insertEquation(const QString &equation) {
    const QString cleanEquation = equation.trimmed();
    if (cleanEquation.isEmpty()) {
        setStatus(tr("Enter an equation to insert"), true);
        return false;
    }

    MediaFormat::Annotation annotation;
    annotation.kind = MediaFormat::EquationAnnotation;
    annotation.id = 0;
    annotation.text = cleanEquation;
    insertAnnotationObject(annotation);
    setStatus(tr("Equation inserted"));
    return true;
}

bool Backend::clipboardHasMedia() const {
    const QMimeData *mime = QGuiApplication::clipboard()->mimeData();
    return mime && (mime->hasImage() || !mime->urls().isEmpty());
}

bool Backend::pasteClipboard() {
    const QMimeData *mime = QGuiApplication::clipboard()->mimeData();
    if (!mime)
        return false;
    if (mime->hasImage()) {
        const QImage image = qvariant_cast<QImage>(mime->imageData());
        if (!image.isNull()) {
            insertImageData(image);
            return true;
        }
    }

    static const QStringList imageExtensions{"png", "jpg", "jpeg", "webp", "gif", "bmp", "svg"};
    static const QStringList videoExtensions{"mp4", "mov", "mkv", "webm", "avi", "m4v"};
    bool inserted = false;
    for (const QUrl &url : mime->urls()) {
        if (!url.isLocalFile())
            continue;
        const QString path = url.toLocalFile();
        const QString extension = QFileInfo(path).suffix().toLower();
        if (imageExtensions.contains(extension))
            inserted = insertImage(path) || inserted;
        else if (videoExtensions.contains(extension))
            inserted = insertVideo(path) || inserted;
    }
    return inserted;
}

void Backend::refreshStats() {
    const QString text = m_document->toRawText();
    static const QRegularExpression wordPattern(QStringLiteral("[\\p{L}\\p{N}’'_-]+"));
    int words = 0;
    for (auto it = wordPattern.globalMatch(text); it.hasNext();) {
        it.next();
        ++words;
    }
    const int characters = qMax(0, m_document->characterCount() - 1);
    int withoutSpaces = 0;
    for (const QChar &c : text)
        if (!c.isSpace() && c != QChar(0x2029))
            ++withoutSpaces;
    const int paragraphs = m_document->blockCount();
    if (words != m_wordCount || characters != m_characterCount || withoutSpaces != m_characterNoSpacesCount
        || paragraphs != m_paragraphCount) {
        m_wordCount = words;
        m_characterCount = characters;
        m_characterNoSpacesCount = withoutSpaces;
        m_paragraphCount = paragraphs;
        emit statsChanged();
    }
}

void Backend::refreshFormat() {
    if (!m_document)
        return;
    QTextCursor cursor = selectionCursor();
    const QTextCharFormat character = cursor.charFormat();
    const QTextBlockFormat block = cursor.blockFormat();

    m_bold = character.fontWeight() >= QFont::Bold;
    m_italic = character.fontItalic();
    m_underline = character.fontUnderline();
    m_strikeOut = character.fontStrikeOut();
    const Qt::Alignment alignment = block.alignment();
    m_alignment = alignment & Qt::AlignHCenter ? 1 : alignment & Qt::AlignRight ? 2 : alignment & Qt::AlignJustify ? 3 : 0;
    m_blockStyle = block.headingLevel();
    QTextList *list = cursor.block().textList();
    m_bulletList = list && list->format().style() != QTextListFormat::ListDecimal;
    m_orderedList = list && list->format().style() == QTextListFormat::ListDecimal;
    m_fontFamily = character.fontFamilies().toStringList().value(0, QStringLiteral("Sans Serif"));
    m_fontSize = character.fontPointSize() > 0 ? character.fontPointSize() : 11.5;

    QString videoPath;
    QString videoTitle;
    const int around[2] = {m_cursorPosition - 1, m_cursorPosition};
    for (const int position : around) {
        if (position < 0 || position >= m_document->characterCount())
            continue;
        if (m_document->characterAt(position) != QChar(MediaFormat::ObjectReplacement))
            continue;
        for (QTextBlock block = m_document->begin(); block.isValid() && videoPath.isEmpty(); block = block.next()) {
            for (auto it = block.begin(); !it.atEnd(); ++it) {
                const QTextFragment fragment = it.fragment();
                if (!fragment.isValid() || position < fragment.position() || position >= fragment.position() + fragment.length())
                    continue;
                const QTextCharFormat format = fragment.charFormat();
                if (format.objectType() == MediaFormat::VideoObjectType) {
                    videoPath = format.property(MediaFormat::VideoPathProperty).toString();
                    videoTitle = format.property(MediaFormat::VideoTitleProperty).toString();
                }
                break;
            }
        }
    }
    m_currentVideoPath = videoPath;
    m_currentVideoTitle = videoTitle;
    m_superscript = character.verticalAlignment() == QTextCharFormat::AlignSuperScript;
    m_subscript = character.verticalAlignment() == QTextCharFormat::AlignSubScript;
    m_inTable = cursor.currentTable() != nullptr;
    m_currentLink = character.isAnchor() ? character.anchorHref() : QString();
    emit formatChanged();
}

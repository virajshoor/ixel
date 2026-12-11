#pragma once

#include "annotationdata.h"
#include "annotationobject.h"
#include "documentio.h"
#include "mediaformat.h"
#include "videoobject.h"

#include <QColor>
#include <QObject>
#include <QTextCursor>
#include <QTextDocument>
#include <QTimer>

#include <memory>

class QQuickTextDocument;

class Backend : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString filePath READ filePath NOTIFY fileChanged)
    Q_PROPERTY(QString fileName READ fileName NOTIFY fileChanged)
    Q_PROPERTY(bool dirty READ dirty NOTIFY dirtyChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(QString statusMessage READ statusMessage NOTIFY statusChanged)
    Q_PROPERTY(bool errorIsVisible READ errorIsVisible NOTIFY statusChanged)
    Q_PROPERTY(int wordCount READ wordCount NOTIFY statsChanged)
    Q_PROPERTY(int characterCount READ characterCount NOTIFY statsChanged)
    Q_PROPERTY(int characterNoSpacesCount READ characterNoSpacesCount NOTIFY statsChanged)
    Q_PROPERTY(int paragraphCount READ paragraphCount NOTIFY statsChanged)
    Q_PROPERTY(bool canUndo READ canUndo NOTIFY undoRedoChanged)
    Q_PROPERTY(bool canRedo READ canRedo NOTIFY undoRedoChanged)
    Q_PROPERTY(bool bold READ bold NOTIFY formatChanged)
    Q_PROPERTY(bool italic READ italic NOTIFY formatChanged)
    Q_PROPERTY(bool underline READ underline NOTIFY formatChanged)
    Q_PROPERTY(bool strikeOut READ strikeOut NOTIFY formatChanged)
    Q_PROPERTY(int alignment READ alignment NOTIFY formatChanged)
    Q_PROPERTY(int blockStyle READ blockStyle NOTIFY formatChanged)
    Q_PROPERTY(bool bulletList READ bulletList NOTIFY formatChanged)
    Q_PROPERTY(bool orderedList READ orderedList NOTIFY formatChanged)
    Q_PROPERTY(QString fontFamily READ fontFamily NOTIFY formatChanged)
    Q_PROPERTY(double fontSize READ fontSize NOTIFY formatChanged)
    Q_PROPERTY(QString currentVideoPath READ currentVideoPath NOTIFY formatChanged)
    Q_PROPERTY(QString currentVideoTitle READ currentVideoTitle NOTIFY formatChanged)
    Q_PROPERTY(bool superscript READ superscript NOTIFY formatChanged)
    Q_PROPERTY(bool subscript READ subscript NOTIFY formatChanged)
    Q_PROPERTY(bool inTable READ inTable NOTIFY formatChanged)
    Q_PROPERTY(QString currentLink READ currentLink NOTIFY formatChanged)
    Q_PROPERTY(bool trackChanges READ trackChanges WRITE setTrackChanges NOTIFY trackChangesChanged)
    Q_PROPERTY(int revisionCount READ revisionCount NOTIFY revisionCountChanged)
    Q_PROPERTY(bool revisionAtCursor READ revisionAtCursor NOTIFY revisionAtCursorChanged)

public:
    explicit Backend(QObject *parent = nullptr);

    QTextDocument *document() const { return m_document; }

    QString filePath() const { return m_filePath; }
    QString fileName() const;
    bool dirty() const;
    bool busy() const { return m_busy; }
    QString statusMessage() const { return m_statusMessage; }
    bool errorIsVisible() const { return m_errorIsVisible; }
    int wordCount() const { return m_wordCount; }
    int characterCount() const { return m_characterCount; }
    int characterNoSpacesCount() const { return m_characterNoSpacesCount; }
    int paragraphCount() const { return m_paragraphCount; }
    bool canUndo() const;
    bool canRedo() const;
    bool bold() const { return m_bold; }
    bool italic() const { return m_italic; }
    bool underline() const { return m_underline; }
    bool strikeOut() const { return m_strikeOut; }
    int alignment() const { return m_alignment; }
    int blockStyle() const { return m_blockStyle; }
    bool bulletList() const { return m_bulletList; }
    bool orderedList() const { return m_orderedList; }
    QString fontFamily() const { return m_fontFamily; }
    double fontSize() const { return m_fontSize; }
    QString currentVideoPath() const { return m_currentVideoPath; }
    QString currentVideoTitle() const { return m_currentVideoTitle; }
    bool superscript() const { return m_superscript; }
    bool subscript() const { return m_subscript; }
    bool inTable() const { return m_inTable; }
    QString currentLink() const { return m_currentLink; }
    bool trackChanges() const { return m_trackChanges; }
    int revisionCount() const { return m_revisionRanges.size(); }
    bool revisionAtCursor() const { return m_revisionAtCursor; }

    Q_INVOKABLE void attachDocument(QObject *quickDocument);
    Q_INVOKABLE void newDocument();
    Q_INVOKABLE bool openDocument(const QString &path);
    Q_INVOKABLE bool saveDocument(const QString &path = {});
    Q_INVOKABLE bool exportPdf(const QString &path);
    Q_INVOKABLE bool mailMerge(const QString &csvPath, const QString &outputDirectory);
    Q_INVOKABLE bool printDocument();

    Q_INVOKABLE void updateCursor(int position, int selectionStart, int selectionEnd);
    Q_INVOKABLE void undo();
    Q_INVOKABLE void redo();
    Q_INVOKABLE void toggleBold();
    Q_INVOKABLE void toggleItalic();
    Q_INVOKABLE void toggleUnderline();
    Q_INVOKABLE void toggleStrikeOut();
    Q_INVOKABLE void setFontFamily(const QString &family);
    Q_INVOKABLE void setFontPointSize(double points);
    Q_INVOKABLE void setAlignment(int alignment);
    Q_INVOKABLE void applyStyle(int headingLevel);
    Q_INVOKABLE void toggleList(bool ordered);
    Q_INVOKABLE void indent(bool increase);
    Q_INVOKABLE void setTextColor(const QColor &color);
    Q_INVOKABLE void setHighlightColor(const QColor &color);
    Q_INVOKABLE void clearFormatting();
    Q_INVOKABLE void toggleSuperscript();
    Q_INVOKABLE void toggleSubscript();
    Q_INVOKABLE void setLineSpacing(double percent);
    Q_INVOKABLE void setParagraphSpacing(double beforePoints, double afterPoints);
    Q_INVOKABLE void transformSelectionCase(bool uppercase);
    Q_INVOKABLE void insertTable(int rows, int columns);
    Q_INVOKABLE void insertTableRow(bool before);
    Q_INVOKABLE void insertTableColumn(bool before);
    Q_INVOKABLE void removeTableRow();
    Q_INVOKABLE void removeTableColumn();
    Q_INVOKABLE void insertHyperlink(const QString &text, const QString &url);
    Q_INVOKABLE void removeHyperlink();
    Q_INVOKABLE void insertPageBreak();
    Q_INVOKABLE void insertDateTime(bool includeTime);
    Q_INVOKABLE void insertText(const QString &text);
    Q_INVOKABLE bool findNext(const QString &needle, bool caseSensitive = false);
    Q_INVOKABLE bool findPrevious(const QString &needle, bool caseSensitive = false);
    Q_INVOKABLE bool replaceCurrent(const QString &needle, const QString &replacement, bool caseSensitive = false);
    Q_INVOKABLE int replaceAll(const QString &needle, const QString &replacement, bool caseSensitive = false);
    Q_INVOKABLE void setTrackChanges(bool enabled);
    Q_INVOKABLE bool acceptChangeAtCursor();
    Q_INVOKABLE bool rejectChangeAtCursor();
    Q_INVOKABLE int acceptAllChanges();
    Q_INVOKABLE int rejectAllChanges();

    Q_INVOKABLE bool insertImage(const QString &path);
    Q_INVOKABLE bool insertVideo(const QString &path);
    Q_INVOKABLE bool insertComment(const QString &text, const QString &author);
    Q_INVOKABLE bool insertFootnote(const QString &text);
    Q_INVOKABLE bool insertEndnote(const QString &text);
    Q_INVOKABLE bool insertCitation(const QString &author, const QString &title, const QString &year, const QString &key = {});
    Q_INVOKABLE bool insertEquation(const QString &equation);
    Q_INVOKABLE bool clipboardHasMedia() const;
    Q_INVOKABLE bool pasteClipboard();
    Q_INVOKABLE void clearStatus();

signals:
    void fileChanged();
    void dirtyChanged();
    void busyChanged();
    void statusChanged();
    void statsChanged();
    void undoRedoChanged();
    void formatChanged();
    void cursorSelectionRequested(int start, int end);
    void trackChangesChanged();
    void revisionCountChanged();
    void revisionAtCursorChanged();

private:
    struct RevisionRange {
        int type = 0;
        int start = 0;
        int end = 0;
        int id = 0;
        QString author;
        QString date;
    };

    QTextCursor selectionCursor() const;
    QList<QTextBlock> selectedBlocks() const;
    void mergeCharFormat(const QTextCharFormat &format);
    void refreshFormat();
    bool findInDirection(const QString &needle, bool backward, bool caseSensitive);
    void refreshStats();
    void insertImageData(const QImage &image, const QString &sourceName = {});
    void setStatus(const QString &message, bool error = false);
    void setFilePath(const QString &path);
    static QString normalizedPath(const QString &pathOrUrl);
    void beginJob();
    void finishJob();
    void applyLoadedDocument(const QString &path, const DocumentIO::LoadedDocument &loaded);
    void insertAnnotationObject(const MediaFormat::Annotation &annotation);
    int nextAnnotationId(int kind) const;
    void handleContentsChange(int position, int charsRemoved, int charsAdded);
    QList<RevisionRange> scanRevisionRanges(int *maxId = nullptr) const;
    void refreshRevisionRanges();
    void resetTrackedSnapshot(bool mirrorCurrent = false);
    void markInsertion(int position, int length, int revisionId, bool updateMirror = false,
                       const QString &continuedAuthor = QString(), const QString &continuedDate = QString());
    void insertDeletion(int position, const QString &text, int revisionId,
                        const QString &continuedAuthor = QString(), const QString &continuedDate = QString());
    void reinsertTrackedDeletion(int position, const QString &text);
    int uniformRevisionType(int position, int length) const;
    bool revisionRangeAtCursor(RevisionRange *result) const;
    void refreshRevisionAtCursor();
    bool applyRevision(const RevisionRange &range, bool accept);
    bool applyRevisionAtCursor(bool accept);
    int applyAllRevisions(bool accept);

    QTextDocument *m_document = nullptr;
    VideoObject m_videoObject;
    AnnotationObject m_annotationObject;
    QString m_filePath;
    QString m_statusMessage;
    bool m_errorIsVisible = false;
    int m_busyJobs = 0;
    bool m_busy = false;
    int m_contentRevision = 0;
    int m_wordCount = 0;
    int m_characterCount = 0;
    int m_characterNoSpacesCount = 0;
    int m_paragraphCount = 0;
    int m_cursorPosition = 0;
    int m_selectionStart = 0;
    int m_selectionEnd = 0;
    int m_imageIndex = 1;
    QTimer m_statsTimer;
    QString m_trackedRawText;
    std::unique_ptr<QTextDocument> m_revisionMirror;
    QList<RevisionRange> m_revisionRanges;
    bool m_trackChanges = false;
    bool m_revisionAtCursor = false;
    bool m_revisionMutation = false;
    int m_nextRevisionId = 1;
    int m_insertionContinuationId = 0;
    int m_insertionContinuationEnd = -1;
    int m_deletionContinuationId = 0;
    int m_deletionContinuationStart = -1;
    int m_deletionContinuationEnd = -1;

    bool m_bold = false;
    bool m_italic = false;
    bool m_underline = false;
    bool m_strikeOut = false;
    int m_alignment = 0;
    int m_blockStyle = 0;
    bool m_bulletList = false;
    bool m_orderedList = false;
    QString m_fontFamily;
    double m_fontSize = 11.5;
    QString m_currentVideoPath;
    QString m_currentVideoTitle;
    bool m_superscript = false;
    bool m_subscript = false;
    bool m_inTable = false;
    QString m_currentLink;
};

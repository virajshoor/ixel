#pragma once

#include <QTextFormat>
#include <QBrush>
#include <QColor>
#include <QDateTime>
#include <QString>
#include <QTextCharFormat>

namespace RevisionFormat {

constexpr int TypeProperty = QTextFormat::UserProperty + 100;
constexpr int IdProperty = QTextFormat::UserProperty + 101;
constexpr int AuthorProperty = QTextFormat::UserProperty + 102;
constexpr int DateProperty = QTextFormat::UserProperty + 103;
constexpr int HadForegroundProperty = QTextFormat::UserProperty + 104;
constexpr int OriginalForegroundProperty = QTextFormat::UserProperty + 105;
constexpr int HadUnderlineProperty = QTextFormat::UserProperty + 106;
constexpr int OriginalUnderlineProperty = QTextFormat::UserProperty + 107;
constexpr int HadStrikeOutProperty = QTextFormat::UserProperty + 108;
constexpr int OriginalStrikeOutProperty = QTextFormat::UserProperty + 109;

constexpr int Insertion = 1;
constexpr int Deletion = 2;


inline void rememberVisualProperties(QTextCharFormat *format) {
    if (format->hasProperty(TypeProperty))
        return;
    const bool hadForeground = format->hasProperty(QTextFormat::ForegroundBrush);
    format->setProperty(HadForegroundProperty, hadForeground);
    if (hadForeground)
        format->setProperty(OriginalForegroundProperty, format->property(QTextFormat::ForegroundBrush));
    const bool hadUnderline = format->hasProperty(QTextFormat::TextUnderlineStyle);
    format->setProperty(HadUnderlineProperty, hadUnderline);
    if (hadUnderline)
        format->setProperty(OriginalUnderlineProperty, format->property(QTextFormat::TextUnderlineStyle));
    const bool hadStrikeOut = format->hasProperty(QTextFormat::FontStrikeOut);
    format->setProperty(HadStrikeOutProperty, hadStrikeOut);
    if (hadStrikeOut)
        format->setProperty(OriginalStrikeOutProperty, format->property(QTextFormat::FontStrikeOut));
}

inline void restoreVisualProperty(QTextCharFormat *format, int visualProperty, int hadProperty, int originalProperty) {
    format->clearProperty(visualProperty);
    if (format->property(hadProperty).toBool())
        format->setProperty(visualProperty, format->property(originalProperty));
}

inline void restoreVisualProperties(QTextCharFormat *format) {
    if (!format->hasProperty(TypeProperty))
        return;
    restoreVisualProperty(format, QTextFormat::ForegroundBrush, HadForegroundProperty, OriginalForegroundProperty);
    restoreVisualProperty(format, QTextFormat::TextUnderlineStyle, HadUnderlineProperty, OriginalUnderlineProperty);
    restoreVisualProperty(format, QTextFormat::FontStrikeOut, HadStrikeOutProperty, OriginalStrikeOutProperty);
}

inline void clearRevisionMarkup(QTextCharFormat *format) {
    restoreVisualProperties(format);
    for (int property = TypeProperty; property <= OriginalStrikeOutProperty; ++property)
        format->clearProperty(property);
}

inline QTextCharFormat revisionFormat(QTextCharFormat format, int type, int revisionId, const QString &author, const QString &date) {
    rememberVisualProperties(&format);
    format.setProperty(TypeProperty, type);
    format.setProperty(IdProperty, revisionId);
    format.setProperty(AuthorProperty, author);
    format.setProperty(DateProperty, date);
    format.setForeground(QBrush(QColor(type == Insertion ? "#047857" : "#dc2626")));
    if (type == Insertion)
        format.setFontUnderline(true);
    else
        format.setFontStrikeOut(true);
    return format;
}

inline QString revisionAuthor() {
    const QString user = qEnvironmentVariable("USER").isEmpty() ? qEnvironmentVariable("USERNAME") : qEnvironmentVariable("USER");
    return user.isEmpty() ? QStringLiteral("Ixel") : user;
}

inline QString revisionDate() {
    return QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
}

} // namespace RevisionFormat

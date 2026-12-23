#include <algorithm>
#include <QFile>
#include <QRegularExpression>
#include <QSaveFile>
#include "SrtModel.h"

static constexpr double WORDS_PER_SEC = 2.5;   // As in make_narrative.py

int SrtModel::rowCount(const QModelIndex &parent) const {
    return parent.isValid() ? 0 : count();
}

QVariant SrtModel::data(const QModelIndex &index, int role) const {
    if ( !index.isValid() || index.row() >= count() ) return {};
    const Line &line = m_lines[index.row()];
    switch ( role ){
        case NumberRole: return line.number;
        case TimeRole: return line.times.left(8);
        case StartSecRole: return line.startSec;
        case SpeakerRole: return line.speaker;
        case LineRole: return line.text;
        case JoinedRole: return line.joined;
        case TooLongRole: return tooLong(index.row());
        default: return {};
    }
}

QHash<int, QByteArray> SrtModel::roleNames() const {
    return {{NumberRole, "number"}, {TimeRole, "time"}, {SpeakerRole, "speaker"}, {LineRole, "line"},
            {JoinedRole, "joined"}, {TooLongRole, "tooLong"}};
}

bool SrtModel::tooLong(int row) const {
    int first = row, next = row + 1;   // The exchange: this line and all joined together with it
    while ( first > 0 && m_lines[first].joined ) first--;
    while ( next < count() && m_lines[next].joined ) next++;
    static const QRegularExpression space("\\s+");
    qsizetype words = 0;
    for ( int i = first; i < next; i++ ) words += m_lines[i].text.split(space, Qt::SkipEmptyParts).size();
    const double until = next < count() ? m_lines[next].startSec : m_lines[next - 1].endSec;
    return double(words) / WORDS_PER_SEC > until - m_lines[first].startSec + 0.5;   // The rate is only about right
}

QString SrtModel::load(const QString &path) {
    QFile file(path);
    if ( !file.open(QIODevice::ReadOnly) ) return path + " can't be opened";
    QString text = QString::fromUtf8(file.readAll());   // Drops the byte order mark
    text.replace("\r\n", "\n");

    static const QRegularExpression blank("\\n[ \\t]*(?:\\n[ \\t]*)+");
    static const QRegularExpression times(R"(^(\d+):(\d+):(\d+)[,.](\d+)\s*-->\s*(\d+):(\d+):(\d+)[,.](\d+)\s*$)");
    static const QRegularExpression speaker(R"(^\[(\+?)\s*([^\]]*)\]:\s*)");
    std::vector<Line> lines;
    for ( const QString &block : text.trimmed().split(blank, Qt::SkipEmptyParts) ){
        QStringList parts = block.split('\n');
        bool ok = false;
        Line line;
        line.number = parts.takeFirst().trimmed().toInt(&ok);
        const auto m = times.match(parts.isEmpty() ? QString() : parts.takeFirst());
        if ( !ok || !m.hasMatch() ) return path + ": not a subtitle: " + block.left(60);
        auto seconds = [&m](int i) {
            return m.captured(i).toInt() * 3600 + m.captured(i + 1).toInt() * 60 + m.captured(i + 2).toInt()
                   + ("0." + m.captured(i + 3)).toDouble();
        };
        line.times = m.captured(0).trimmed();
        line.startSec = seconds(1);
        line.endSec = seconds(5);
        line.text = parts.join('\n').trimmed();
        if ( const auto s = speaker.match(line.text); s.hasMatch() ){
            line.joined = !s.captured(1).isEmpty();
            line.speaker = s.captured(2);
            line.text.remove(0, s.capturedLength());
        }
        lines.push_back(line);
    }

    beginResetModel();
    m_path = path;
    m_lines = lines;
    endResetModel();
    emit countChanged();
    setDirty(false);
    return "";
}

QString SrtModel::save() {
    for ( int row = count() - 1; row >= 0; row-- ){
        if ( m_lines[row].text.trimmed().isEmpty() ) removeLine(row);
    }
    QString text;
    for ( const Line &line : m_lines ){
        text += QString::number(line.number) + "\n" + line.times + "\n";
        if ( !line.speaker.isEmpty() ) text += (line.joined ? "[+" : "[") + line.speaker + "]: ";
        text += line.text + "\n\n";
    }
    QSaveFile file(m_path);
    if ( !file.open(QIODevice::WriteOnly) || file.write(text.toUtf8()) < 0 || !file.commit() )
        return m_path + " not saved: " + file.errorString();
    setDirty(false);
    return "";
}

void SrtModel::setLine(int row, const QString &text) {
    if ( row < 0 || row >= count() ) return;
    // An empty line would end the subtitle
    static const QRegularExpression breaks("\\s*\\n\\s*");
    QString oneLine = text;
    oneLine.replace(breaks, " ");
    if ( m_lines[row].text == text || m_lines[row].text == oneLine ) return;
    m_lines[row].text = oneLine.trimmed();
    emit dataChanged(index(row), index(row), {LineRole});
    tooLongChanged();
    setDirty(true);
}

void SrtModel::setJoined(int row, bool joined) {
    // The file has the mark with the speaker's name
    if ( row < 1 || row >= count() || m_lines[row].joined == joined || m_lines[row].speaker.isEmpty() ) return;
    m_lines[row].joined = joined;
    emit dataChanged(index(row), index(row), {JoinedRole});
    tooLongChanged();
    setDirty(true);
}

void SrtModel::removeLine(int row) {
    if ( row < 0 || row >= count() ) return;
    // The answer to this line isn't one to the line before
    const bool unjoin = row + 1 < count() && m_lines[row + 1].joined && !m_lines[row].joined;
    beginRemoveRows({}, row, row);
    m_lines.erase(m_lines.begin() + row);
    endRemoveRows();
    if ( unjoin ){
        m_lines[row].joined = false;
        emit dataChanged(index(row), index(row), {JoinedRole});
    }
    tooLongChanged();
    emit countChanged();
    setDirty(true);
}

void SrtModel::tooLongChanged() {
    if ( count() > 0 ) emit dataChanged(index(0), index(count() - 1), {TooLongRole});
}

void SrtModel::setDirty(bool dirty) {
    if ( dirty == m_dirty ) return;
    m_dirty = dirty;
    emit dirtyChanged();
}

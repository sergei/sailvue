#ifndef SAILVUE_SRTMODEL_H
#define SAILVUE_SRTMODEL_H

#include <vector>
#include <QAbstractListModel>
#include <qqml.h>

// The lines of a narration .srt, to correct before their voices are made. Lines keep their numbers when others are
// deleted, so the MP3s made before keep their names.
class SrtModel : public QAbstractListModel {
    Q_OBJECT
    QML_ELEMENT

    Q_PROPERTY(bool dirty READ dirty NOTIFY dirtyChanged)
    Q_PROPERTY(int count READ count NOTIFY countChanged)
public:
    enum Roles { NumberRole = Qt::UserRole + 1, TimeRole, StartSecRole, SpeakerRole, LineRole,
                 JoinedRole,      // Starts as the line before ends: "[+Joe]: ..." in the file
                 TooLongRole };   // With the lines joined to it, takes longer to say than there is until the next one

    using QAbstractListModel::QAbstractListModel;

    [[nodiscard]] int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    [[nodiscard]] QVariant data(const QModelIndex &index, int role) const override;
    [[nodiscard]] QHash<int, QByteArray> roleNames() const override;

    [[nodiscard]] bool dirty() const { return m_dirty; }
    [[nodiscard]] int count() const { return int(m_lines.size()); }

    // Both return an error, empty on success
    Q_INVOKABLE QString load(const QString &path);
    Q_INVOKABLE QString save();   // Leaves out the lines without text

    Q_INVOKABLE void setLine(int row, const QString &text);
    Q_INVOKABLE void setJoined(int row, bool joined);
    Q_INVOKABLE void removeLine(int row);

signals:
    void dirtyChanged();
    void countChanged();

private:
    struct Line {
        int number = 0;
        QString times;     // As in the file: 00:00:08,500 --> 00:00:19,500
        double startSec = 0, endSec = 0;
        QString speaker;   // May be empty
        bool joined = false;
        QString text;
    };
    [[nodiscard]] bool tooLong(int row) const;
    void tooLongChanged();   // Of any line: joined lines share their time
    void setDirty(bool dirty);

    QString m_path;
    std::vector<Line> m_lines;
    bool m_dirty = false;
};

#endif //SAILVUE_SRTMODEL_H

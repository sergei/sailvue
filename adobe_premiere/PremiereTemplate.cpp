#include "PremiereTemplate.h"

#include <algorithm>
#include <QByteArray>
#include <QHash>
#include <QStringList>
#include <QXmlStreamReader>
#include <zlib.h>

static constexpr double TICKS_PER_SEC = 254016000000.;

static QByteArray gunzip(const std::filesystem::path &file) {
    QByteArray data;
    gzFile gz = gzopen(file.string().c_str(), "rb");
    if ( gz == nullptr ) return data;
    char buffer[1 << 16];
    int n;
    while ( (n = gzread(gz, buffer, sizeof buffer)) > 0 ) data.append(buffer, n);
    if ( n < 0 ) data.clear();
    gzclose(gz);
    return data;
}

std::optional<double> PremiereTemplate::introSec(const std::filesystem::path &prproj) {
    // Sequence -> its track groups -> their tracks -> their clips. Only the video ones are kept in groups and tracks.
    QHash<QString, double> clipEnds;
    QHash<QString, QStringList> groups, tracks;
    QStringList cutGroups;
    bool found = false;

    QXmlStreamReader xml(gunzip(prproj));
    if ( !xml.readNextStartElement() ) return {};
    while ( xml.readNextStartElement() ){   // The objects are the children of the root
        const QString type = xml.name().toString();
        const auto attributes = xml.attributes();
        const QString id = (attributes.hasAttribute("ObjectUID") ? attributes.value("ObjectUID")
                                                                 : attributes.value("ObjectID")).toString();
        const bool isClip = type == QLatin1String("VideoClipTrackItem"), isTrack = type == QLatin1String("VideoClipTrack"),
                isGroup = type == QLatin1String("VideoTrackGroup"), isSequence = type == QLatin1String("Sequence");
        if ( !isClip && !isTrack && !isGroup && !isSequence ){
            xml.skipCurrentElement();
            continue;
        }
        QStringList refs;
        QString name;
        for ( int depth = 1; depth > 0 && !xml.atEnd(); ){
            const auto token = xml.readNext();
            if ( token == QXmlStreamReader::EndElement ) depth--;
            if ( token != QXmlStreamReader::StartElement ) continue;
            depth++;
            const auto element = xml.name();
            if ( (isTrack && element == QLatin1String("TrackItem")) || (isGroup && element == QLatin1String("Track"))
                 || (isSequence && element == QLatin1String("Second")) ){
                const auto a = xml.attributes();
                refs << (a.hasAttribute("ObjectURef") ? a.value("ObjectURef") : a.value("ObjectRef")).toString();
            } else if ( isClip && element == QLatin1String("End") ){
                clipEnds[id] = xml.readElementText().toDouble() / TICKS_PER_SEC;
                depth--;
            } else if ( isSequence && depth == 2 && element == QLatin1String("Name") ){
                name = xml.readElementText();
                depth--;
            }
        }
        if ( isTrack ) tracks[id] = refs;
        if ( isGroup ) groups[id] = refs;
        if ( isSequence && name == QLatin1String("01-FIRST-CUT") ){
            cutGroups = refs;
            found = true;
        }
    }
    if ( xml.hasError() || !found ) return {};

    double end = 0;
    for ( const QString &group : cutGroups )
        for ( const QString &track : groups.value(group) )
            for ( const QString &clip : tracks.value(track) )
                end = std::max(end, clipEnds.value(clip));
    return end;
}

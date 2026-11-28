#include "EmbeddedArtHelper.h"

#include <QFileInfo>
#include <taglib/attachedpictureframe.h>
#include <taglib/flacfile.h>
#include <taglib/flacpicture.h>
#include <taglib/id3v2tag.h>
#include <taglib/mp4coverart.h>
#include <taglib/mp4file.h>
#include <taglib/mpegfile.h>

namespace honeycomb {

namespace {

QString picTypeLabel(int type) {
    switch (type) {
    case 3:  return "Front Cover";
    case 4:  return "Back Cover";
    case 5:  return "Leaflet / Booklet";
    case 6:  return "Disc / Media";
    case 7:  return "Lead Artist";
    case 8:  return "Artist";
    case 9:  return "Conductor";
    case 10: return "Band / Orchestra";
    default: return "Artwork";
    }
}

} // namespace

QVector<EmbeddedArtImage> extractAllEmbeddedArtworks(const QString& filePath) {
    QVector<EmbeddedArtImage> out;
    if (filePath.isEmpty() || !QFileInfo::exists(filePath)) return out;
    const QString ext = QFileInfo(filePath).suffix().toLower();
    const QByteArray local = filePath.toUtf8();

    if (ext == "mp3") {
        TagLib::MPEG::File f(local.constData());
        if (f.isValid() && f.ID3v2Tag()) {
            const auto frames = f.ID3v2Tag()->frameListMap()["APIC"];
            for (auto* fr : frames) {
                auto* apic = dynamic_cast<TagLib::ID3v2::AttachedPictureFrame*>(fr);
                if (!apic) continue;
                const auto bv = apic->picture();
                QPixmap px;
                if (px.loadFromData(reinterpret_cast<const uchar*>(bv.data()), static_cast<uint>(bv.size()))) {
                    out.append({picTypeLabel(static_cast<int>(apic->type())), px});
                }
            }
        }
    } else if (ext == "flac") {
        TagLib::FLAC::File f(local.constData());
        if (f.isValid()) {
            for (auto* pic : f.pictureList()) {
                if (!pic) continue;
                const auto bv = pic->data();
                QPixmap px;
                if (px.loadFromData(reinterpret_cast<const uchar*>(bv.data()), static_cast<uint>(bv.size()))) {
                    out.append({picTypeLabel(static_cast<int>(pic->type())), px});
                }
            }
        }
    } else if (ext == "m4a" || ext == "mp4" || ext == "aac" || ext == "alac") {
        TagLib::MP4::File f(local.constData());
        if (f.isValid() && f.tag()) {
            const auto items = f.tag()->itemMap();
            if (items.contains("covr")) {
                const auto list = items["covr"].toCoverArtList();
                int idx = 0;
                for (const auto& ca : list) {
                    const auto bv = ca.data();
                    QPixmap px;
                    if (px.loadFromData(reinterpret_cast<const uchar*>(bv.data()), static_cast<uint>(bv.size()))) {
                        out.append({idx == 0 ? "Front Cover" : QString("Picture %1").arg(idx + 1), px});
                        ++idx;
                    }
                }
            }
        }
    }

    return out;
}

bool appendEmbeddedArtwork(const QString& filePath, const QByteArray& jpegBytes, int pictureType) {
    if (filePath.isEmpty() || jpegBytes.isEmpty() || !QFileInfo::exists(filePath)) return false;
    const QString ext = QFileInfo(filePath).suffix().toLower();
    const QByteArray local = filePath.toUtf8();
    const TagLib::ByteVector bv(jpegBytes.constData(), static_cast<unsigned int>(jpegBytes.size()));

    if (ext == "mp3") {
        TagLib::MPEG::File f(local.constData());
        if (!f.isValid()) return false;
        auto* tag = f.ID3v2Tag(true);
        if (!tag) return false;
        auto* frame = new TagLib::ID3v2::AttachedPictureFrame();
        frame->setMimeType("image/jpeg");
        frame->setType(static_cast<TagLib::ID3v2::AttachedPictureFrame::Type>(pictureType));
        frame->setPicture(bv);
        tag->addFrame(frame);
        return f.save();
    }
    if (ext == "flac") {
        TagLib::FLAC::File f(local.constData());
        if (!f.isValid()) return false;
        auto* pic = new TagLib::FLAC::Picture();
        pic->setMimeType("image/jpeg");
        pic->setType(static_cast<TagLib::FLAC::Picture::Type>(pictureType));
        pic->setData(bv);
        f.addPicture(pic);
        return f.save();
    }
    if (ext == "m4a" || ext == "mp4" || ext == "alac") {
        TagLib::MP4::File f(local.constData());
        if (!f.isValid() || !f.tag()) return false;
        TagLib::MP4::CoverArtList list;
        if (f.tag()->contains("covr")) {
            list = f.tag()->item("covr").toCoverArtList();
        }
        list.append(TagLib::MP4::CoverArt(TagLib::MP4::CoverArt::JPEG, bv));
        f.tag()->setItem("covr", list);
        return f.save();
    }
    return false;
}

} // namespace honeycomb

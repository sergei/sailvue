#ifndef SAILVUE_CAMERABASE_H
#define SAILVUE_CAMERABASE_H

#include <atomic>
#include <optional>
#include <string>
#include "../InstrDataReader.h"
#include "navcomputer/IProgressListener.h"

class CameraClipInfo {
public:
    CameraClipInfo(std::string clipFileName, uint64_t ulClipStartUtcMs, uint64_t ulClipEndUtcMs,
                     std::list<InstrumentInput> *pInstrDataList, int w, int h)
                     : m_clipFileName(std::move(clipFileName)),
                       m_ulClipStartUtcMs(ulClipStartUtcMs), m_ulClipEndUtcMs(ulClipEndUtcMs), m_pInstrDataList(pInstrDataList),
                       m_width(w), m_height(h){

    }
    // With the shift of the clip: when synced by the gyro this is instrument UTC, else the camera's own
    [[nodiscard]] uint64_t getClipStartUtcMs() const { return m_ulClipStartUtcMs + m_shiftMs; }
    [[nodiscard]] uint64_t getClipEndUtcMs() const { return m_ulClipEndUtcMs + m_shiftMs; }
    void setShiftMs(int64_t ms) { m_shiftMs = ms; }
    [[nodiscard]] int64_t getShiftMs() const { return m_shiftMs; }
    // What the gyro says the shift should be; none if it did not match the compass
    std::optional<int64_t> gyroOffsetMs;
    [[nodiscard]] const std::string &getFileName() const {return m_clipFileName;}
    [[nodiscard]] int getWidth() const { return m_width; }
    [[nodiscard]] int getHeight() const { return m_height; }
    std::list<InstrumentInput> *getInstrData() {return m_pInstrDataList;};
    // File played by the preview player, empty if the clip has no preview
    [[nodiscard]] const std::string &getPreviewFileName() const { return m_previewFileName; }
    void setPreviewFileName(const std::string &fileName) { m_previewFileName = fileName; }

protected:
    const std::string m_clipFileName;
    const int m_width;
    const int m_height;
    uint64_t m_ulClipStartUtcMs = 0;
    uint64_t m_ulClipEndUtcMs = 0;
    std::list<InstrumentInput> *m_pInstrDataList = nullptr;
    std::string m_previewFileName;
    std::atomic<int64_t> m_shiftMs{0};   // The worker reads it too
};

class CameraBase {
public:
    CameraBase(const std::string& cameraName, const std::string& cameraClipExtension,
               InstrDataReader& rInstrDataReader, IProgressListener& rProgressListener);

    void processClipsDir(const std::string &stClipsDir, const std::string &stWorkDir);
    std::list<CameraClipInfo *> &getClipList() {return m_clipInfoList; };

protected:
    static void storeCacheFile(const std::filesystem::path &cacheFile, const std::list<InstrumentInput>& instrDataList);
    void ReadCacheAndSummary(const std::filesystem::path &pathCacheFile, const std::filesystem::path &pathSummaryFile,
                             std::list<InstrumentInput> &instrData, int &width, int &height);
    void processClipFile(const std::string &mp4FileName, const std::filesystem::path &cacheDir,
                                     const std::filesystem::path &summaryDir);
    // Returns width, height
    virtual std::tuple<int , int >  readClipFile(const std::string &clipFileName, std::list<InstrumentInput> &listInputs) = 0;
    // Returns the file the preview player should play for the clip, empty if there is none
    virtual std::string findPreviewFile(const std::string &clipFileName) { return clipFileName; }


protected:
    InstrDataReader& m_rInstrDataReader;
    IProgressListener& m_rProgressListener;
    std::list<CameraClipInfo *> m_clipInfoList;
    uint64_t m_ulClipStartUtcMs = 0;
    uint64_t m_ulClipEndUtcMs = 0;
    std::string m_cameraName;
    std::string m_cameraClipExtension;
};


#endif //SAILVUE_CAMERABASE_H

#ifndef SAILVUE_INSTA360_H
#define SAILVUE_INSTA360_H

#include <string>
#include "../InstrDataReader.h"
#include "navcomputer/IProgressListener.h"
#include "cameras/CameraBase.h"


class Insta360 : public CameraBase{
public:
    Insta360(InstrDataReader& rInstrDataReader, IProgressListener& rProgressListener);
    // VID_<date>_<time>_00_<n>.insv -> LRV_<date>_<time>_01_<n>.lrv in the same folder, empty if it does not exist
    static std::string findLrvProxy(const std::string &insvFileName);
private:
    std::string findPreviewFile(const std::string &clipFileName) override;
    std::tuple<int , int >  readClipFile(const std::string &clipFileName, std::list<InstrumentInput> &listInputs) override;
};


#endif //SAILVUE_INSTA360_H

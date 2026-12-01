#include "records.h"
#include <sys/stat.h>

static bool selfTestFiles = false;

bool use_self_test_files(const bool selfTest) {
    if (!selfTest) {
        selfTestFiles = false;
        return true;
    }

    const bool folderExists = access(SELF_TEST_FOLDER, F_OK) == 0;
    const int madeFolder = folderExists ? 0 : mkdir(SELF_TEST_FOLDER, 0777);

    if (madeFolder != 0) {
        LOG_ERROR("ER0127", "Self test folder %s could not be made", SELF_TEST_FOLDER);
        return false;
    }

    selfTestFiles = true;
    return true;
}

const char *working_path(const working_path_t &path) {
    return selfTestFiles ? path.selfTest : path.navigator;
}

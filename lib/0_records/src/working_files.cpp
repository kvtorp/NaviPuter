#include "records.h"
#include <sys/stat.h>
#include <fcntl.h>

static bool selfTestFiles = false;
static bool testDataCopies = false;
static uint32_t switches = 0;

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

bool use_test_data_copies(const bool selfTest) {
    char folder[DATA_PATH_LENGTH];

    // The navigator's copies while the folders are made: a failure leaves them in use
    switches += testDataCopies ? 1 : 0;
    testDataCopies = false;

    if (!selfTest) {
        return true;
    }

    const bool selfTestFolderMade = use_self_test_files(true);
    use_self_test_files(false);

    if (!selfTestFolderMade) {
        return false;
    }

    testDataCopies = true;

    for (uint8_t copy = 0; copy < DATA_COPIES; copy++) {
        const bool folderNamed = data_copy_folder(copy, folder, sizeof(folder));
        const bool folderExists = folderNamed && access(folder, F_OK) == 0;
        const int madeFolder = folderExists ? 0 : mkdir(folder, 0777);

        if (!folderNamed || madeFolder != 0) {
            LOG_ERROR("ER0130", "Self test data copy folder %s could not be made", folder);
            testDataCopies = false;
            return false;
        }
    }

    switches++;
    return true;
}

uint32_t data_copies_switched() {
    return switches;
}

bool data_copy_folder(const uint8_t copy, char *path, const size_t size) {
    const bool onCard = copy < DATA_SET_SD_COPIES;
    const unsigned number = onCard ? copy + 1 : copy - DATA_SET_SD_COPIES + 1;

    const int length = testDataCopies ? snprintf(path, size, "%s/%u", SELF_TEST_FOLDER, (unsigned) copy + 1)
                                     : snprintf(path, size, "%s/%u", onCard ? "/sd/navi" : "/flash/navi", number);

    if (copy >= DATA_COPIES || length < 0 || (size_t) length >= size) {
        LOG_ERROR("ER0128", "No folder for data copy %u", (unsigned) copy + 1);
        return false;
    }

    return true;
}

bool data_copy_path(const uint8_t copy, const char *file, char *path, const size_t size) {
    const bool folderMade = data_copy_folder(copy, path, size);

    if (!folderMade) {
        return false;
    }

    const size_t folderLength = strlen(path);
    const int length = snprintf(path + folderLength, size - folderLength, "/%s", file);

    if (length < 0 || (size_t) length >= size - folderLength) {
        LOG_ERROR("ER0129", "The path of %s in data copy %u is too long", file, (unsigned) copy + 1);
        return false;
    }

    return true;
}

bool file_exists(const char *path) {
    const int fileDescriptor = open(path, O_RDONLY);

    if (fileDescriptor < 0) {
        return false;
    }

    close(fileDescriptor);
    return true;
}

#pragma once

#if !defined(_WIN32)
#define PATH_DELIMITER '/'
#define PATH_DELIMITER_STR "/"
#define PATH_DELIMITER_WSTR L"/"
#else
#define PATH_DELIMITER '\\'
#define PATH_DELIMITER_STR "\\"
#define PATH_DELIMITER_WSTR L"\\"
#endif

// cvRoundTrip <file>... — reads each file as JSON, writes it, reads that back, and checks the two
// values are the same: types, values, order. Reports files it cannot read, with the reason.
// Used on every panel and profile in the repository; plan step 7.3 compares against the old reader.

#include "cv/Json.h"

#include <cstdio>
#include <fstream>
#include <sstream>

int main (int argc, char** argv)
{
    int read = 0, unreadable = 0, changed = 0;
    for (int i = 1; i < argc; ++i)
    {
        std::ifstream in (argv[i], std::ios::binary);
        std::stringstream buffer;
        buffer << in.rdbuf();
        std::string text = buffer.str();
        if (text.rfind ("\xEF\xBB\xBF", 0) == 0) text.erase (0, 3); // a byte-order mark is not JSON
        try
        {
            const cv::Value v = cv::parse (text);
            ++read;
            if (! (cv::parse (cv::write (v)) == v))
            {
                ++changed;
                std::printf ("CHANGED %s\n", argv[i]);
            }
        }
        catch (const std::exception& e)
        {
            ++unreadable;
            std::printf ("UNREADABLE %s: %s\n", argv[i], e.what());
        }
    }
    std::printf ("%d read, %d unreadable, %d changed on a round trip\n", read, unreadable, changed);
    return (unreadable == 0 && changed == 0) ? 0 : 1;
}

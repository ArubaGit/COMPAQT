#include <unordered_map>
#include <vector>

class TileDims {
private:
    std::unordered_map<std::string, std::unordered_map<int, std::vector<int>>> tilesForFGDetection;

public:
    TileDims() {
        std::unordered_map<int, std::vector<int>> dims;

        ////////// For FG Detection ///////////////////////////////////////
        dims[0] = {320, 192, 320, 192, 0};
        dims[1] = {640, 192, 320, 192, 0};
        dims[2] = {960, 192, 320, 192, 0};
        dims[3] = {1280, 192, 320, 192, 0};
        dims[4] = {320, 384, 320, 192, 0};
        dims[5] = {640, 384, 320, 192, 0};
        dims[6] = {960, 384, 320, 192, 0};
        dims[7] = {1280, 384, 320, 192, 0};
        dims[8] = {320, 576, 320, 192, 0};
        dims[9] = {640, 576, 320, 192, 0};
        dims[10] = {960, 576, 320, 192, 0};
        dims[11] = {1280, 576, 320, 192, 0};
        dims[12] = {320, 720, 320, 144, 0};
        dims[13] = {640, 720, 320, 144, 0};
        dims[14] = {960, 720, 320, 144, 0};
        dims[15] = {1280, 720, 320, 144, 0};

        // Uncomment for 960x540
        /*dims[0] = {192, 128, 192, 128, 0};
        dims[1] = {448, 128, 256, 128, 0};
        dims[2] = {704, 128, 256, 128, 0};
        dims[3] = {960,128, 256, 128, 0};
        dims[4] = {192, 256, 192, 128, 0};
        dims[5] = {448, 256, 256, 128, 0};
        dims[6] = {704, 256, 256, 128, 0};
        dims[7] = {960, 256, 256, 128, 0};
        dims[8] = {192, 386, 192, 130, 0};
        dims[9] = {448, 386, 256, 130, 0};
        dims[10] = {704, 386, 256, 130, 0};
        dims[11] = {960, 386, 256, 130, 0};
        dims[12] = {192, 540, 192, 154, 0};
        dims[13] = {448, 540, 256, 154, 0};
        dims[14] = {704, 540, 256, 154, 0};
        dims[15] = {960, 540, 256, 154, 0};*/

        tilesForFGDetection["1280x720"] = dims;
    }

    std::unordered_map<std::string, std::unordered_map<int, std::vector<int>>> getTileForFGDetectionHashMap() {
        return tilesForFGDetection;
    }
};

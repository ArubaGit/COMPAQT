#include <opencv2/opencv.hpp>
#include <opencv2/dnn.hpp>
#include <opencv2/highgui.hpp>
#include <opencv2/imgproc.hpp>
#include <opencv2/core.hpp>

#include <iostream>
#include <string>
#include <set>
#include <vector>
#include <sstream>
#include <iomanip>
#include <thread>
#include "TileDims.h"
#include <X11/Xlib.h>
#include <X11/Xutil.h>

using namespace cv;
using namespace std;


class TilesOfFGAndBG {
public:
    std::string fgTiles;
    std::string bgTiles;

    std::string getFGTiles() {
       // cout << "Returned FG Tiles " << this->fgTiles <<endl;
        return this->fgTiles;
    }

    std::string getBGTiles() {
        //cout << "Returned BG Tiles " << this->bgTiles <<endl;
        return this->bgTiles;
    }

    void setFGTiles(const std::string& tiles) {
        this->fgTiles += tiles;
        //cout << "The FG Tiles were set to " << this->fgTiles <<endl;
    }

    void setBGTiles(const std::string& tiles) {
        this->bgTiles += tiles;
        //cout << "The BG Tiles were set to " << this->bgTiles <<endl;
    }

    void reset() {
        this->fgTiles = "";
        this->bgTiles = "";
    }
};


class ForegroundDetection {
private:
    std::string modelFile = "deploy.prototxt";
    std::string weightsFile = "res10_300x300_ssd_iter_140000.caffemodel";

    cv::dnn::Net model;
    TileDims tiles;
    TilesOfFGAndBG& tilesString;
    float minConfidence;

public:
    ForegroundDetection(TileDims tileDims, TilesOfFGAndBG& tiles, float minConfidence)
        : tiles(tileDims), tilesString(tiles), minConfidence(minConfidence) {
        try {
            model = cv::dnn::readNetFromCaffe(modelFile, weightsFile);
            std::cout << "Model loaded successfully" << std::endl;
        } catch (const cv::Exception& e) {
            std::cerr << "Error loading model: " << e.what() << std::endl;
            throw;
        }
    }

    std::vector<int> getTile(double x, double y, double w, double h) {
        auto tilehashmap = tiles.getTileForFGDetectionHashMap().at("1280x720");
        std::vector<int> tilesWithFaces;

        for (int d = 2; d < 17; d++) {
            if (x < tilehashmap[d - 2][0] && y < tilehashmap[d - 2][1] && y > (tilehashmap[d - 2][1] - tilehashmap[d - 2][3]) &&
                x > (tilehashmap[d - 2][0] - tilehashmap[d - 2][2]) && tilehashmap[d - 2][4] == 0) {
                tilesWithFaces.push_back(d - 2);
            }

            bool b = (tilehashmap[d - 2][1] > y) && ((tilehashmap[d - 2][1] - tilehashmap[d - 2][3]) < (y + h)) && (((d - 5) % 4) != 0);
            if ((tilehashmap[d - 2][0] < (x + w) && tilehashmap[d - 2][0] > x) && b) {
                tilesWithFaces.push_back((d - 2) + 4);
            }
            if ((tilehashmap[d - 2][1] < (y + h)) && (tilehashmap[d - 2][1] > y) && (tilehashmap[d - 2][0] > x) &&
                ((tilehashmap[d - 2][0] - tilehashmap[d - 2][2]) < (x + w)) && (d < 14)) {
                tilesWithFaces.push_back((d - 2) + 4);
            }
        }
        return tilesWithFaces;
    }
    std::set<int> tilesWithFaces(cv::Mat& detections, int screenWidth, int screenHeight) {
        std::set<int> tilesWithFaces;
        int numOfFaces = detections.size[2];
        
        // Reshape detections to 2D: rows = numOfFaces, cols = 7 (since we have 7 elements per detection)
        cv::Mat reshapedDetections = detections.reshape(1, detections.total() / 7);

        //std::cout << "Number of faces detected: " << numOfFaces << std::endl;

        for (int face = 0; face < numOfFaces; face++) {
            float conf = reshapedDetections.at<float>(face, 2);
            //std::cout << "Face " << face << " confidence: " << conf << std::endl;
            if (conf > minConfidence) {
                double face_x = reshapedDetections.at<float>(face, 3) * screenWidth;
                double face_y = reshapedDetections.at<float>(face, 4) * screenHeight;
                double face_w = reshapedDetections.at<float>(face, 5) * screenWidth - face_x;
                double face_h = reshapedDetections.at<float>(face, 6) * screenHeight - face_y;
                //std::cout << "Face " << face << " coordinates: (" << face_x << ", " << face_y << ", " << face_w << ", " << face_h << ")" << std::endl;
                auto tiles = getTile(face_x, face_y, face_w, face_h);
                tilesWithFaces.insert(tiles.begin(), tiles.end());
            }
        }
        return tilesWithFaces;
    }

    cv::Mat inferFromImage(cv::Mat& image) {
        // Create a blob from the input image
        cv::Mat blob = cv::dnn::blobFromImage(image, 1.0, cv::Size(600, 600), cv::Scalar(104.0, 177.0, 123.0));
        //std::cout << "Blob created from image" << std::endl;
        // Set the blob as the input to the model
        model.setInput(blob);
        // Run the forward pass to get the detections
        cv::Mat detections = model.forward();
       // std::cout << "Forward pass completed" << std::endl;

        // Print debug message to check number of detections
        //std::cout << "Number of detections: " << detections.size[2] << std::endl;
        return detections;
    }

    cv::Mat captureScreen() {
        Display* display = XOpenDisplay(nullptr);
        Window root = DefaultRootWindow(display);
        XWindowAttributes attributes = {0};
        XGetWindowAttributes(display, root, &attributes);

        int width = attributes.width;
        int height = attributes.height;
        //cout << "Width is " << width << endl;
        //cout << "Height is " << height << endl;

        XImage* img = XGetImage(display, root, 0, 0, width, height, AllPlanes, ZPixmap);

        cv::Mat mat(height, width, CV_8UC4, img->data);  // Using CV_8UC4 to ensure correct interpretation

        cv::Mat matConverted;
        cv::cvtColor(mat, matConverted, cv::COLOR_RGBA2RGB);  // Convert RGBA to RGB

        XDestroyImage(img);
        XCloseDisplay(display);
        cv::imwrite("output.png", matConverted);

        //std::cout << "Screen captured successfully" << std::endl;
        return matConverted;
}

    void infer() {
        tilesString.reset();
        cv::Mat screenCapture = captureScreen();
        cv::Mat faces = inferFromImage(screenCapture);
        auto foregroundTiles = tilesWithFaces(faces, screenCapture.cols, screenCapture.rows);
        //  cout<<"The foreground tiles are "<<endl;
        // for(auto it: foregroundTiles)
        //    cout<< it<<","<<endl;

        if (foregroundTiles.empty()) {
            tilesString.setFGTiles("01,02,03,04,05,06,07,08,");
            tilesString.setBGTiles("09,10,11,12,13,14,15,");
            //cout << "The foreground tiles were empty " << endl;
        } else {
            std::set<int> tilesForBody;
            for (int i = 1; i < 16; i++) {
                if (foregroundTiles.count(i) && !tilesForBody.count(i)) {
                    tilesString.setFGTiles(formatTileIndex(i) + ",");
                    if ((i + 4) < 16) {
                        tilesString.setFGTiles(formatTileIndex(i + 4) + ",");
                        tilesForBody.insert(i + 4);
                    }
                } else {
                    if (!tilesForBody.count(i)) {
                        tilesString.setBGTiles(formatTileIndex(i) + ",");
                    }
                }
            }
        }
    }

    void run() {
        try {
            auto start = std::chrono::high_resolution_clock::now();
            infer();
            auto end = std::chrono::high_resolution_clock::now();
            std::chrono::duration<double> elapsed = end - start;
            //std::cout << "[FG Detection Time] " << elapsed.count() << " seconds" << std::endl;
        } catch (const std::exception& e) {
            std::cerr << "Exception: " << e.what() << std::endl;
        }
    }

    std::string formatTileIndex(int index) {
        std::ostringstream oss;
        oss << std::setw(2) << std::setfill('0') << index;
        return oss.str();
    }
};































// #include <opencv2/core.hpp>
// #include <opencv2/highgui.hpp>
// #include <opencv2/imgproc.hpp>
// #include <opencv2/dnn.hpp>
// #include <iostream>
// #include <vector>
// #include <unordered_set>
// #include <string>
// #include <unordered_map>
// #include "TileDims.h"
// #include <opencv2/core/mat.hpp>
// #include <opencv2/core/types.hpp>
// #include <X11/Xlib.h>
// #include <X11/Xutil.h>
// #include <cstdint>
// #include <vector>


// using namespace cv;
// using namespace std;

// class TilesOfFGAndBG {
// public:
//     string fgTiles = "";
//     string bgTiles = "";

//     string getFGTiles() {
//         return fgTiles;
//     }

//     string getBGTiles() {
//         return bgTiles;
//     }

//     void setFGTiles(string tiles) {
//         fgTiles += tiles;
//     }

//     void setBGTiles(string tiles) {
//         bgTiles += tiles;
//     }

//     void reset() {
//         fgTiles = "";
//         bgTiles = "";
//     }
// };

// class ForegroundDetection {
// private:
//     string modelFile = "/home/nrl/Desktop/Aruba/Code/Server/deploy.prototxt";
//     string weightsFile = "/home/nrl/Desktop/Aruba/Code/Server/res10_300x300_ssd_iter_140000.caffemodel";
//     cv::dnn::Net model;
//     TileDims tiles;
//     TilesOfFGAndBG tilesString;
//     float minConfidence;

// public:
//      ForegroundDetection(TileDims tileDims, TilesOfFGAndBG tiles, float minConfidence) :
//     tiles(tileDims),
//     tilesString(tiles),
//     minConfidence(minConfidence)
//         {
//     try {
//         model = cv::dnn::readNetFromCaffe(modelFile, weightsFile);
//         std::cout << "ForegroundDetection Constructor" << std::endl;
//     } catch (const cv::Exception& e) {
//         std::cerr << "Exception caught in ForegroundDetection constructor: " << e.msg << std::endl;
//         // Handle the exception or rethrow if needed
//     }
// }


//     vector<int> getTile(double x, double y, double w, double h) {
//         unordered_map<int, vector<int>> tilehashmap = tiles.getTileForFGDetectionHashMap()["1280x720"];
//         vector<int> tilesWithFaces;

//         for (int d = 2; d < 17; d++) {
//             if (x < tilehashmap[d - 2][0] && y < tilehashmap[d - 2][1] &&
//                 y > (tilehashmap[d - 2][1] - tilehashmap[d - 2][3]) &&
//                 x > (tilehashmap[d - 2][0] - tilehashmap[d - 2][2]) &&
//                 tilehashmap[d - 2][4] == 0) {
//                 tilesWithFaces.push_back(d - 2); // Select the tile which contains the top left corner of the BBox
//             }
//             bool b = (tilehashmap[d - 2][1] > y) && ((tilehashmap[d - 2][1] - tilehashmap[d - 2][3]) < (y + h)) && (((d - 5) % 4) != 0);
//             if ((tilehashmap[d - 2][0] < (x + w)) && (tilehashmap[d - 2][0] > x) && b) {
//                 tilesWithFaces.push_back((d - 2) + 4);   // Select the tile in the right of current tile if BBox extends into it
//             }
//             if ((tilehashmap[d - 2][1] < (y + h)) && (tilehashmap[d - 2][1] > y) && (tilehashmap[d - 2][0] > x) &&
//                 ((tilehashmap[d - 2][0] - tilehashmap[d - 2][2]) < (x + w)) && (d < 14)) {
//                 tilesWithFaces.push_back((d - 2) + 4);   // Select the tile at the bottom of current tile if BBox extends into it
//             }
//         }

        
//         return tilesWithFaces;
//     }

  

// std::unordered_set<int> tilesWithFaces(cv::Mat detections, int screenWidth, int screenHeight) {
//     std::unordered_set<int> tilesWithFaces;
//     int numOfFaces = detections.size[2];
//     for (int face = 0; face < numOfFaces; face++) {
//         double conf = detections.at<double>(cv::Vec<int, 4>{0, 0, face, 2});
//         if (conf > this->minConfidence) {
//             double face_x = detections.at<double>(cv::Vec<int, 4>{0, 0, face, 3}) * screenWidth;
//             double face_y = detections.at<double>(cv::Vec<int, 4>{0, 0, face, 4}) * screenHeight;
//             double face_w = detections.at<double>(cv::Vec<int, 4>{0, 0, face, 5}) * screenWidth - face_x;
//             double face_h = detections.at<double>(cv::Vec<int, 4>{0, 0, face, 6}) * screenHeight - face_y;
//             std::vector<int> tileVector = this->getTile(face_x, face_y, face_w, face_h);
//             std::unordered_set<int> tile(tileVector.begin(), tileVector.end());

//         }
//     }
    
//     return tilesWithFaces;
// }



//     cv::Mat inferFromImage(cv::Mat image) {
//     cv::Mat blob = cv::dnn::blobFromImage(image, 1.0, cv::Size(600, 600), cv::Scalar(104.0, 177.0, 123.0));
//     this->model.setInput(blob);
//     cv::Mat detections = this->model.forward();
//     return detections;
// }

//    cv::Mat captureScreen() {
//     Display* display = XOpenDisplay(nullptr);
//     Window root = DefaultRootWindow(display);
//     XWindowAttributes attributes = {0};
//     XGetWindowAttributes(display, root, &attributes);

//     int width = attributes.width;
//     int height = attributes.height;

//     XImage* img = XGetImage(display, root, 0, 0, width, height, AllPlanes, ZPixmap);
//     cv::Mat mat(height, width, CV_8UC3, img->data);

//     cv::Mat matConverted;
//     cv::cvtColor(mat, matConverted, cv::COLOR_BGR2RGB);

//     XDestroyImage(img);
//     XCloseDisplay(display);

//     return matConverted;
// }


//     void infer() {
//         tilesString.reset();
//         Mat screenCapture = captureScreen();
//         Mat faces = inferFromImage(screenCapture);
//         unordered_set<int> foregroundTiles = tilesWithFaces(faces, screenCapture.cols, screenCapture.rows);

//         if (foregroundTiles.empty()) {
//             tilesString.setFGTiles("01,02,03,04,05,06,07,08,");
//             tilesString.setBGTiles("09,10,11,12,13,14,15,");
//         } else {
//             unordered_set<int> tilesForBody;
//             for (int i = 1; i < 16; i++) {
//                 if (foregroundTiles.count(i) != 0 && tilesForBody.count(i) == 0) {
//                     tilesString.setFGTiles(to_string(i) + ",");
//                     tilesString.setFGTiles(to_string(i + 4) + ","); // adding one extra tile fo body +4th tile
//                     tilesForBody.insert(i + 4);
//                 } else {
//                     if (tilesForBody.count(i) == 0) {
//                         tilesString.setBGTiles(to_string(i) + ",");
//                     }
//                 }
//             }
//         }
//     }

//       void run() {
//         try {
//             cout<<"I am inside run method of foreground Detection"<<endl;
//             infer();
//     }
//      catch (std::exception& e) {
//             std::cerr << "Exception in Foreground detection: " << e.what() << std::endl;
//         }
//       }
// };


// ForegroundDetection.cpp
// C++17 translation of the Java ForegroundDetection example.
// Requires OpenCV (core, imgproc, highgui, dnn) and X11 for screen capture on Linux.
//
// Build (example, Linux):
// g++ -std=c++17 ForegroundDetection.cpp -c `pkg-config --cflags --libs opencv4` -lX11 -pthread
//
// Notes:
// - Set modelFile and weightsFile paths appropriately.
// - Provide real TileDims data (see TileDims::getTileForFGDetectionHashMap()).

#include <opencv2/opencv.hpp>
#include <opencv2/dnn.hpp>

#include <iostream>
#include <string>
#include <vector>
#include <unordered_map>
#include <array>
#include <set>
#include <mutex>
#include <thread>
#include <atomic>
#include <sstream>
#include <algorithm>
#include <stdexcept>
#include <cstring>
#include <chrono>
#include "TileDims.h"

// Networking headers (POSIX)
#include <sys/socket.h>
#include <arpa/inet.h>
#include <unistd.h>

// X11 for screen capture (Linux only)
#include <X11/Xlib.h>
#include <X11/Xutil.h>

using namespace cv;
using namespace cv::dnn;
using namespace std;

// ---------- Simple holders that mirror original Java classes ----------

struct ReturnTypeHolder {
    int screenWidth = 0;
    int screenHeight = 0;
};

class TilesOfFGAndBG {
public:
    std::mutex m;
    std::string fgTiles = "";
    std::string bgTiles = "";

    std::string getFGTiles() {
        std::lock_guard<std::mutex> lg(m);
        return fgTiles;
    }
    std::string getBGTiles() {
        std::lock_guard<std::mutex> lg(m);
        return bgTiles;
    }
    void setFGTiles(const std::string &tiles) {
        std::lock_guard<std::mutex> lg(m);
        fgTiles += tiles;
    }
    void setBGTiles(const std::string &tiles) {
        std::lock_guard<std::mutex> lg(m);
        bgTiles += tiles;
    }
    void reset() {
        std::lock_guard<std::mutex> lg(m);
        fgTiles.clear();
        bgTiles.clear();
    }
};

struct FGDetectionType {
    std::string face = "face";
    std::string saliency = "saliency";
};


////--------- Saliency class-------------------////
class SaliencyDetector {
private:
    int connPort;
    std::string device;

public:
    SaliencyDetector(int port, const std::string& device)
        : connPort(port), device(device) {}

    void run() {
        // Build command string
        std::string command = "python3 EDN/saliencyDetector.py " 
                            + std::to_string(connPort) + " " + device;

        std::cout << "Running: " << command << std::endl;

        // Open pipe to process
        FILE* pipe = popen(command.c_str(), "r");
        if (!pipe) {
            throw std::runtime_error("Failed to start saliency detector process");
        }

        try {
            char buffer[256];
            while (fgets(buffer, sizeof(buffer), pipe) != nullptr) {
                std::cout << buffer; // print process output line by line
            }
        } catch (const std::exception& e) {
            std::cerr << "Exception in saliency: " << e.what() << std::endl;
        }

        // Clean up
        pclose(pipe);
    }
};
// ---------- ForegroundDetection class ----------

class ForegroundDetection {
public:
    std::string modelFile = "model/deploy.prototxt";
    std::string weightsFile = "model/res10_300x300_ssd_iter_140000.caffemodel";

    FGDetectionType fgDetectionType;
    Net model;
    TileDims tiles;
    TilesOfFGAndBG& tilesString;
    float minConfidence;
    std::string detectionType;
    int saliencyDetectorConnectionPort;
    int saliencySocket = -1;
    ReturnTypeHolder returnTypeHolder;

    ForegroundDetection(TileDims tileDims, TilesOfFGAndBG& tilesOut, float minConf, const std::string &detType, int saliencyPort) :
            tiles(tileDims), tilesString(tilesOut), minConfidence(minConf), detectionType(detType), saliencyDetectorConnectionPort(saliencyPort)
    {
        model = readNetFromCaffe(modelFile, weightsFile);
        if (model.empty()) {
            cerr << "Failed to load DNN model. Check modelFile/weightsFile paths.\n";
            throw runtime_error("Failed to load DNN model");
        }

        if (detectionType == fgDetectionType.saliency) {
            saliencySocket = connectToPythonCodeForSaliencyDetection(saliencyDetectorConnectionPort);
        }
    }

    ~ForegroundDetection() {
        if (saliencySocket != -1) {
            close(saliencySocket);
        }
    }

    int connectToPythonCodeForSaliencyDetection(int port) {
        const char* serverIP = "127.0.0.1";
        int sock = socket(AF_INET, SOCK_STREAM, 0);
        if (sock < 0) {
            perror("socket");
            throw runtime_error("Failed to create socket");
        }
        sockaddr_in serv_addr;
        memset(&serv_addr, 0, sizeof(serv_addr));
        serv_addr.sin_family = AF_INET;
        serv_addr.sin_port = htons(port);
        if (inet_pton(AF_INET, serverIP, &serv_addr.sin_addr) <= 0) {
            close(sock);
            throw runtime_error("Invalid address / Address not supported");
        }
        if (connect(sock, (struct sockaddr*)&serv_addr, sizeof(serv_addr)) < 0) {
            close(sock);
            perror("connect");
            throw runtime_error("Connection to Python saliency server failed");
        }
        cout << "Connected To Server: " << serverIP << " on port: " << port << " for saliency detection.\n";
        return sock;
    }

    void closeConnectionWithPythonCodeForSaliencyDetection(int socketfd) {
        if (socketfd != -1) {
            shutdown(socketfd, SHUT_RDWR);
            close(socketfd);
        }
    }

    std::string detectSalientObjects(int socketfd) {
        const char *message = "GET";
        ssize_t sent = send(socketfd, message, strlen(message), 0);
        if (sent < 0) {
            perror("send");
            throw runtime_error("Failed to send GET to saliency server");
        }
        char buffer[4096];
        ssize_t bytesRead = recv(socketfd, buffer, sizeof(buffer)-1, 0);
        if (bytesRead < 0) {
            perror("recv");
            throw runtime_error("Failed to read from saliency server");
        } else if (bytesRead == 0) {
            return std::string("-1");
        }
        buffer[bytesRead] = '\0';
        return std::string(buffer);
    }

    Mat convertToMatFromString(const std::string &input) {
        vector<string> parts;
        string s = input;
        while (!s.empty() && (s.back() == ';' || s.back() == '\n' || s.back() == '\r')) s.pop_back();
        stringstream ss(s);
        string token;
        while (getline(ss, token, ';')) {
            if (!token.empty()) parts.push_back(token);
        }
        if (parts.size() < 3) return Mat();

        try {
            int sw = stoi(parts[parts.size()-2]);
            int sh = stoi(parts[parts.size()-1]);
            returnTypeHolder.screenWidth = sw;
            returnTypeHolder.screenHeight = sh;
        } catch (...) {
            throw runtime_error("Failed to parse screen width/height from saliency output");
        }

        size_t bboxCount = parts.size() - 2;
        Mat mat((int)bboxCount, 4, CV_32S);
        for (size_t i = 0; i < bboxCount; ++i) {
            const string &p = parts[i];
            vector<int> nums;
            stringstream ss(p);
            string tok;
            while (getline(ss, tok, ',')) nums.push_back(stoi(tok));
            if (nums.size() < 4) throw runtime_error("BBox parse error");
            mat.at<int>((int)i, 0) = nums[0];
            mat.at<int>((int)i, 1) = nums[1];
            mat.at<int>((int)i, 2) = nums[2];
            mat.at<int>((int)i, 3) = nums[3];
        }
        return mat;
    }

    std::vector<int> getTile(double x, double y, double w, double h) {
        // Equivalent to: HashMap<Integer, int[]> tilehashmap = tiles.getTileForFGDetectionHashMap().get("1280x720");
        auto tileMap = tiles.getTileForFGDetectionHashMap().at("1280x720");

        std::vector<int> tilesWithFaces;

        for (int d = 2; d < 17; d++) {
            auto& vals = tileMap.at(d - 2); // int[] in Java -> std::vector<int> in C++
            int tx = vals[0]; // tile x
            int ty = vals[1]; // tile y
            int tw = vals[2]; // tile width
            int th = vals[3]; // tile height
            int flag = vals[4];

            // Top-left corner inside tile
            if (x < tx && y < ty && y > (ty - th) && x > (tx - tw) && flag == 0) {
                tilesWithFaces.push_back(d - 2);
            }

            // Right overlap condition
            bool b = (ty > y) && ((ty - th) < (y + h)) && (((d - 5) % 4) != 0);
            if ((tx < (x + w) && tx > x) && b) {
                tilesWithFaces.push_back((d - 2) + 4);
            }

            // Bottom overlap condition
            if ((ty < (y + h)) && (ty > y) && (tx > x) && ((tx - tw) < (x + w)) && (d < 14)) {
                tilesWithFaces.push_back((d - 2) + 4);
            }
        }

        return tilesWithFaces;
    }

    set<int> tilesWithFaces(const Mat &detections, int screenWidth, int screenHeight) {
        set<int> tilesWithFaces;
         
        if (detectionType == fgDetectionType.face) {
            cv::Mat reshapedDetections = detections.reshape(1, detections.total() / 7);
            if (detections.dims != 4) return tilesWithFaces;
            int numOfFaces = detections.size[2];
            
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
        } else if (detectionType == fgDetectionType.saliency) {
            if (detections.empty()) return tilesWithFaces;
            for (int r = 0; r < detections.rows; ++r) {
                double det_x = detections.at<int>(r, 0);
                double det_y = detections.at<int>(r, 1);
                double det_x2 = detections.at<int>(r, 2);
                double det_y2 = detections.at<int>(r, 3);
                double det_w = det_x2 - det_x;
                double det_h = det_y2 - det_y;
                auto v = getTile(det_x, det_y, det_w, det_h);
                tilesWithFaces.insert(v.begin(), v.end());
            }
        }
        return tilesWithFaces;
    }

    Mat inferFromImage(const Mat &image) {
        Mat blob = blobFromImage(image, 1.0, Size(600,600), Scalar(104.0, 177.0, 123.0), false, false);
        model.setInput(blob);
        return model.forward();
    }

    Mat captureScreen() {
        Display* disp = XOpenDisplay(nullptr);
        if (!disp) throw runtime_error("Cannot open X display");
        Window root = DefaultRootWindow(disp);
        XWindowAttributes gwa;
        XGetWindowAttributes(disp, root, &gwa);
        int width = gwa.width;
        int height = gwa.height;
        XImage* img = XGetImage(disp, root, 0, 0, width, height, AllPlanes, ZPixmap);
        if (!img) {
            XCloseDisplay(disp);
            throw runtime_error("Failed to get XImage");
        }
        Mat mat(height, width, CV_8UC4);
        memcpy(mat.data, img->data, width * height * 4);
        Mat matBGR;
        cvtColor(mat, matBGR, COLOR_BGRA2BGR);
        XDestroyImage(img);
        XCloseDisplay(disp);
        return matBGR;
    }

    void infer() {
        tilesString.reset();
        set<int> foregroundTiles;
        Mat screenCapture;
        Mat faces;

        if (detectionType == fgDetectionType.face) {
            screenCapture = captureScreen();
            faces = inferFromImage(screenCapture);
            foregroundTiles = tilesWithFaces(faces, screenCapture.cols, screenCapture.rows);
        } else if (detectionType == fgDetectionType.saliency) {
            int ww = returnTypeHolder.screenWidth;
            int hh = returnTypeHolder.screenHeight;
            string detectedSalientObjectsString = "-1";
            try {
                detectedSalientObjectsString = detectSalientObjects(saliencySocket);
            } catch (const exception &e) {
                cerr << "Saliency detection error: " << e.what() << '\n';
                detectedSalientObjectsString = "-1";
            }
            if (detectedSalientObjectsString != "-1") {
                Mat m = convertToMatFromString(detectedSalientObjectsString);
                if (returnTypeHolder.screenWidth != 0) ww = returnTypeHolder.screenWidth;
                if (returnTypeHolder.screenHeight != 0) hh = returnTypeHolder.screenHeight;
                faces = m;
                foregroundTiles = tilesWithFaces(faces, ww, hh);
            }
        } else {
            throw invalid_argument(detectionType + " is invalid argument.");
        }

        if (foregroundTiles.empty()) {
            tilesString.setFGTiles("01,02,03,04,05,06,07,08,");
            tilesString.setBGTiles("09,10,11,12,13,14,15,");
        } else if (foregroundTiles.size() == 15) {
            tilesString.setFGTiles("01,02,03,04,05,06,07,08,09,10,11,12,13,14,");
            tilesString.setBGTiles("15,");
        } else {
            set<int> tilesForBody;
            for (int i = 1; i < 16; ++i) {
                if (foregroundTiles.count(i) && !tilesForBody.count(i)) {
                    char buf[8];
                    snprintf(buf, sizeof(buf), "%02d", i);
                    tilesString.setFGTiles(string(buf) + ",");
                    if ((i + 4) < 16) {
                        snprintf(buf, sizeof(buf), "%02d", i + 4);
                        tilesString.setFGTiles(string(buf) + ",");
                        tilesForBody.insert(i + 4);
                    }
                } else {
                    if (!tilesForBody.count(i)) {
                        char buf[8];
                        snprintf(buf, sizeof(buf), "%02d", i);
                        tilesString.setBGTiles(string(buf) + ",");
                    }
                }
            }
        }
    }

    void run() {
        try {
            auto start = chrono::high_resolution_clock::now();
            infer();
            auto end = chrono::high_resolution_clock::now();
            chrono::duration<double, std::milli> ms = end - start;
            cout << "[FG Detection Time] " << ms.count() << " ms\n";
        } catch (const exception &e) {
            cerr << "Exception in ForegroundDetection::run: " << e.what() << '\n';
            if (saliencySocket != -1) {
                closeConnectionWithPythonCodeForSaliencyDetection(saliencySocket);
                saliencySocket = -1;
            }
            throw;
        }
    }
};

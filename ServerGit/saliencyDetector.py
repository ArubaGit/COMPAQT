from __future__ import annotations

env_file = "env/bin/activate_this.py"
# Activating virtualenv for current interpreter
try:
    exec(compile(open(env_file, "rb").read(), env_file, 'exec'), dict(__file__=env_file))
except Exception as e:
    print("Exception in exec", e)

import mss.screenshot
import torch
import mss, sys
import cv2, socket
from typing import Literal, Tuple
import numpy as np
from numpy.typing import NDArray
from torch.autograd import Variable
import torch.nn.functional as F
from collections import OrderedDict
from models import model as net
from skimage.measure import label, regionprops # type: ignore

def captureScreenShot() -> mss.screenshot.ScreenShot:
    with mss.mss() as sct:
        mon = sct.monitors[0]
        # The screen part to capture
        monitor = {
            "top": mon["top"] + 0,      # 100px from the top
            "left": mon["left"] + 0,    # 100px from the left
            "width": 1280,
            "height": 720,
            "mon": 0,
        }
        ss: mss.screenshot.ScreenShot = sct.grab(monitor)
#         print(ss, type(ss))
    return ss

def startServer(server_ip: str, server_port: int):
    # Setting up socket connection
    socketConection: socket.socket = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    socketConection.bind((server_ip, server_port))
    socketConection.listen(2)
    connection, address = socketConection.accept()
    print(f"Connected To: {address}")
    return connection

def convertToString(arr: NDArray, screenW: int, screenH: int) -> str:
    s = ""
    if len(arr) == 0:
        return "-1"
    else:
        for _i in arr:
            s += str(",".join([f"{_}" for _ in _i])) + ";"
        s += f"{screenW};{screenH};"
        return s

def preprocessImage(image: NDArray, image_size: Tuple[int]) -> NDArray:
    mean = [0.406, 0.456, 0.485]
    std = [0.225, 0.224, 0.229]

    # resize and normalize the image
    preprocessImg = cv2.resize(image, (image_size[0], image_size[1]))
    preprocessImg = preprocessImg.astype(np.float32) / 255.
    preprocessImg -= mean
    preprocessImg /= std

    preprocessImg = preprocessImg[:,:, ::-1].copy()
    preprocessImg = preprocessImg.transpose((2, 0, 1))
    preprocessImg = torch.from_numpy(preprocessImg).unsqueeze(0)
    return Variable(preprocessImg)

@torch.no_grad()
def getSaliencyMap(model: net.EDN, image: NDArray, device: str, image_size: Tuple[int]) -> NDArray:
    if device != "cpu":
        img = image.cuda()
    else:
        img = image

    img_out = model(img)[:, 0, :, :].unsqueeze(dim=0)
    img_out = F.interpolate(img_out, size=image_size, mode='bilinear', align_corners=False)
    return (img_out*255).data.cpu().numpy()[0, 0].astype(np.uint8)

def getBoundingBox(salMap: NDArray) -> NDArray:
    #############################################################################
    # The following code is from https://stackoverflow.com/questions/73282135/computing-bounding-boxes-from-a-mask-image-tensorflow-or-other
    thresh = 127
    mask_0 = cv2.threshold(salMap, thresh, 255, cv2.THRESH_BINARY)[1]
    mask_1 = mask_0[:,:]
    lbl_0 = label(mask_1)
    props = regionprops(lbl_0)
    bboxes: list[list] = []
    for prop in props:
        # print('Found bbox', prop.bbox)
        # cv2.rectangle(mask_0, (prop.bbox[1], prop.bbox[0]), (prop.bbox[3], prop.bbox[2]), (255, 0, 0), 2)
        bboxes.append([prop.bbox[1], prop.bbox[0], prop.bbox[3], prop.bbox[2]]) # x1,y1; x2,y2
    return np.array(bboxes)

def checkForTriggerMessage(sock: socket.socket, trigger_message: str) -> bool:
    if sock.recv(10).decode("utf-8") == trigger_message:
        return True

def main(
        trigger_message: str,
        server_ip: str="127.0.0.1",
        server_port: int=9001,
        arch: Literal["resnet50", "vgg16"]="resnet50",
        device: str="gpu",
        image_size: Tuple[int]=(384, 384),    # (width, height)
        ):

    if arch == "resnet50":
        modelName = "EDN/pretrained/EDN-R50.pth" # "pretrained/resnet50-19c8e357.pth"
    elif arch == "vgg16":
        modelName = "EDN/pretrained/EDN-VGG16.pth" # "pretrained/5stages_vgg16_bn-6c64b313.pth"
    else:
        raise NotImplementedError(f"Invalid input {arch}.")

    model = net.EDN(arch)

    state_dict = torch.load(modelName, map_location=torch.device(device))
    new_keys = []
    new_values = []
    for key, value in zip(state_dict.keys(), state_dict.values()):
        new_keys.append(key.replace('module.', ''))
        new_values.append(value)
    new_dict = OrderedDict(list(zip(new_keys, new_values)))
    model.load_state_dict(new_dict)

    if device != "cpu":
        model = model.cuda()

    model.eval()
    print("starting server")
    conn: socket.socket = startServer(server_ip, server_port)
    while True:
        try:
            if checkForTriggerMessage(conn, trigger_message):
                img: mss.screenshot.ScreenShot = captureScreenShot()
                image = np.array(img, dtype=np.uint8)
                image = np.flip(image[:, :, :3], 2)

                processedImage: NDArray = preprocessImage(image, image_size)

                salMap: NDArray = getSaliencyMap(model, processedImage, device, image.shape[:2])

                bboxes: NDArray = getBoundingBox(salMap)

                byts = bytes(convertToString(bboxes, salMap.shape[1], salMap.shape[0]), "utf-8")
                # print(byts)
                # byts = bytes(convertToString(bboxes, 1920, 1080), "utf-8")
                conn.send(byts)
        except Exception as e:
            # print(e)
            conn.shutdown(socket.SHUT_RDWR)
            conn.close()
            break

if __name__ == '__main__':    
    # print(sys.argv, sys.argv[1])
    print("Inside saliency detector")

    SERVER_IP = "127.0.0.1"
    SERVER_PORT = int(sys.argv[1])
    DEVICE = str(sys.argv[2])
    SEND_BUFFER_SIZE = 1024
    TRIGGER_MESSAGE = "GET"

    try:
        print("starting detector")
        main(
            arch="resnet50",
            device=DEVICE,
            image_size=(384, 384),    # (width, height)
            server_ip=SERVER_IP,
            server_port=SERVER_PORT,
            trigger_message=TRIGGER_MESSAGE
        )
    except Exception as e:
        print("Execption in Main", e)
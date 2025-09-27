from tkinter import *
from tkinter.ttk import *
from time import time

root = Tk()
root.title("")  # No title

# Remove window decorations (optional: uncomment if you want no title bar)
# root.overrideredirect(True)

# Set window size and move to top-left corner
# root.geometry("300x50+0+0")  # Width x Height + X + Y
root.geometry("300x60+50+152")  # Width x Height + X + Y


# Time update function
def timeFunc():
    current_time = time()
    time_str = current_time % 1000
    time_str = format(time_str, '.3f').zfill(7)
    label.config(text=time_str)
    label.after(10, timeFunc)

# Create label
label = Label(root, font=("Arial", 40), background="white", foreground="black")
label.pack(anchor='center', side="left")

# Start clock
timeFunc()

# Start GUI loop
root.mainloop()

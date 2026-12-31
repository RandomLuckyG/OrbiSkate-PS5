"""Makes the small pictures the plugin holds from the ones in assets/. Needs Pillow.

    python ps5/make_pictures.py
prosperoskate_icon.png: 256 x 256, the notifications' icon. prosperoskate_menu.a8: the menu's logo, its opacity alone,
one byte a pixel, 414 x 180.
"""
import os
from PIL import Image
A = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), 'assets')
Image.open(os.path.join(A, 'prosperoskate_1.jpeg')).convert('RGBA').resize((256, 256), Image.LANCZOS).save(os.path.join(A, 'prosperoskate_icon.png'), optimize=True)
a = Image.open(os.path.join(A, 'prospero_menu_icon.png')).getchannel('A')
a = a.crop(a.point(lambda v: 255 if v > 16 else 0).getbbox()).resize((414, 180), Image.LANCZOS)
open(os.path.join(A, 'prosperoskate_menu.a8'), 'wb').write(a.tobytes())

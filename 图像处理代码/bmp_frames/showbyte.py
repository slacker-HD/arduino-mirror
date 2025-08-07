from PIL import Image
import argparse
import os
import numpy as np

def image_to_binary_array(input_path, output_width=64, output_height=64, threshold=200, invert=False):
    """将图片转换为二进制字节数组"""
    try:
        with Image.open(input_path) as img:
            img_gray = img.convert('L')
            img_resized = img_gray.resize((output_width, output_height), Image.LANCZOS)
            pixels = list(img_resized.getdata())
            
            mono_pixels = []
            for p in pixels:
                if invert:
                    mono_pixels.append(1 if p > threshold else 0)
                else:
                    mono_pixels.append(1 if p < threshold else 0)
            
            byte_array = []
            for i in range(0, len(mono_pixels), 8):
                byte = 0
                for j in range(8):
                    if i + j < len(mono_pixels):
                        byte |= (mono_pixels[i + j] << j)
                byte_array.append(byte)
            
            return byte_array
    except Exception as e:
        print(f"处理图片 {input_path} 出错: {str(e)}")
        return None

def generate_arduino_code(byte_array, variable_name="image_data"):
    """生成Arduino格式的PROGMEM数组代码"""
    if not byte_array:
        return ""
        
    code = f"// 生成的 {variable_name} 数组\n"
    code += f"const unsigned char {variable_name}[] PROGMEM = {{\n"
    
    for i, byte in enumerate(byte_array):
        if i % 8 == 0:
            code += "  "
        code += f"0x{byte:02X}, "
        if (i + 1) % 8 == 0:
            code += "\n"
    
    if code.endswith(", \n"):
        code = code[:-3] + "\n"
    elif code.endswith(", "):
        code = code[:-2]
    
    code += "};\n\n"
    return code

def get_image_files(directory):
    """获取目录下所有图片文件"""
    image_extensions = ('.jpg', '.jpeg', '.png', '.bmp', '.gif', '.tiff')
    if not os.path.isdir(directory):
        print(f"错误：目录 '{directory}' 不存在")
        return []
    
    image_files = []
    for f in os.listdir(directory):
        file_path = os.path.join(directory, f)
        if os.path.isfile(file_path) and f.lower().endswith(image_extensions):
            image_files.append(f)
    
    image_files.sort()
    return image_files

def display_correct_image(byte_array, width, height, save_path=None):
    """显示二进制数组对应的图像（与Arduino效果一致）"""
    # 创建白色背景的像素数组
    pixels = np.ones((height, width), dtype=np.uint8) * 255
    byte_width = (width + 7) // 8  # 计算每行需要的字节数
    
    for row in range(height):
        row_start = row * byte_width  # 当前行的起始字节索引
        
        for col in range(width):
            # 计算当前像素所在的字节索引
            byte_index = row_start + (col // 8)
            if byte_index >= len(byte_array):
                continue  # 防止数组越界
            
            # 使用正确的位序：col % 8（与Arduino一致）
            bit_position = col % 8
            
            # 检查该位是否为1，若是则绘制黑色像素
            if (byte_array[byte_index] & (1 << bit_position)) != 0:
                pixels[row, col] = 0
    
    # 转换为PIL图像并显示
    img = Image.fromarray(pixels, mode='L')
    img.show(title=f"二进制图像预览（{width}x{height}）")
    
    # 保存图像（如果指定路径）
    if save_path:
        img.save(save_path)
        print(f"预览图像已保存至: {save_path}")
    
    return img

if __name__ == "__main__":
    parser = argparse.ArgumentParser(description='批量转换图片并显示二进制图像')
    parser.add_argument('--dir', default=os.getcwd(), help=f'图片目录，默认当前目录：{os.getcwd()}')
    parser.add_argument('--width', type=int, default=64, help='输出宽度，默认64')
    parser.add_argument('--height', type=int, default=64, help='输出高度，默认64')
    parser.add_argument('--threshold', type=int, default=200, help='黑白阈值，默认200')
    parser.add_argument('--invert', action='store_true', help='反转颜色')
    parser.add_argument('--output', default='arduino_images.txt', help='输出代码文件路径')
    parser.add_argument('--show-images', action='store_true', help='显示每个图片的二进制预览')
    parser.add_argument('--save-previews', help='保存预览图像的目录（可选）')
    
    args = parser.parse_args()
    
    print(f"正在处理目录：{args.dir}")
    image_files = get_image_files(args.dir)
    
    if not image_files:
        print("未找到任何图片文件")
        exit(1)
    
    print(f"找到 {len(image_files)} 个图片文件，开始处理...")
    all_code = "// 批量生成的图片二进制数组\n"
    all_code += f"// 生成参数: 尺寸={args.width}x{args.height}, 阈值={args.threshold}, 反转={args.invert}\n\n"
    
    # 创建预览图像保存目录（如果指定）
    if args.save_previews and not os.path.exists(args.save_previews):
        os.makedirs(args.save_previews)
    
    for img_file in image_files:
        print(f"处理中：{img_file}")
        input_path = os.path.join(args.dir, img_file)
        
        # 生成变量名
        var_name = os.path.splitext(img_file)[0]
        var_name = ''.join(c if c.isalnum() or c == '_' else '_' for c in var_name)
        
        # 转换图片为二进制数组
        byte_array = image_to_binary_array(
            input_path=input_path,
            output_width=args.width,
            output_height=args.height,
            threshold=args.threshold,
            invert=args.invert
        )
        
        if byte_array:
            # 生成Arduino代码
            all_code += generate_arduino_code(byte_array, var_name)
            
            # 显示/保存预览图像
            if args.show_images or args.save_previews:
                preview_save_path = None
                if args.save_previews:
                    preview_name = f"preview_{var_name}.bmp"
                    preview_save_path = os.path.join(args.save_previews, preview_name)
                
                display_correct_image(
                    byte_array,
                    width=args.width,
                    height=args.height,
                    save_path=preview_save_path
                )
    
    # 保存生成的代码
    with open(args.output, 'w', encoding='utf-8') as f:
        f.write(all_code)
    
    print(f"\n处理完成！代码已保存至：{os.path.abspath(args.output)}")
    print(f"共处理 {len(image_files)} 个图片文件")
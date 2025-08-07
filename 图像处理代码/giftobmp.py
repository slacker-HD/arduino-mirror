from PIL import Image
import os
import argparse

def extract_gif_frames(gif_path, output_dir="bmp_frames", prefix="frame", start_index=0):
    """
    将GIF动画的每一帧提取为BMP格式图片
    
    参数:
        gif_path: GIF文件路径
        output_dir: 输出文件夹名称
        prefix: 输出文件前缀
        start_index: 起始帧编号
    """
    # 创建输出目录
    os.makedirs(output_dir, exist_ok=True)
    
    try:
        # 打开GIF文件
        with Image.open(gif_path) as gif:
            frame_count = 0
            current_index = start_index
            
            # 循环提取每一帧
            while True:
                try:
                    # 定位到当前帧
                    gif.seek(frame_count)
                    
                    # 转换为RGB模式（BMP需要RGB格式）
                    frame = gif.convert('RGB')
                    
                    # 生成输出文件名
                    output_filename = f"{prefix}_{current_index:04d}.bmp"
                    output_path = os.path.join(output_dir, output_filename)
                    
                    # 保存为BMP
                    frame.save(output_path, format='BMP')
                    print(f"已保存: {output_path}")
                    
                    frame_count += 1
                    current_index += 1
                    
                except EOFError:
                    # 所有帧处理完毕
                    break
        
        print(f"\n处理完成，共提取 {frame_count} 帧")
        print(f"文件保存至: {os.path.abspath(output_dir)}")
        
    except Exception as e:
        print(f"处理失败: {str(e)}")

if __name__ == "__main__":
    # 设置命令行参数
    parser = argparse.ArgumentParser(description='将GIF动画拆分为BMP帧')
    parser.add_argument('gif_file', help='GIF文件路径')
    parser.add_argument('--output', default='bmp_frames', help='输出文件夹，默认bmp_frames')
    parser.add_argument('--prefix', default='frame', help='文件名前缀，默认frame')
    parser.add_argument('--start', type=int, default=0, help='起始编号，默认0')
    
    args = parser.parse_args()
    
    # 调用函数提取帧
    extract_gif_frames(
        gif_path=args.gif_file,
        output_dir=args.output,
        prefix=args.prefix,
        start_index=args.start
    )

# E01–E06公开资料来源

检索日期：2026-07-29。

## E01 Grove Vision AI Module V2

- Seeed官方Wiki：<https://wiki.seeedstudio.com/grove_vision_ai_v2/>
- 官方页面确认CSI接口、PDM麦克风、MicroSD、Type-C、Grove接口、XIAO兼容性，并提供原理图、布局文件和外壳STP资源。
- 项目记录采用已确认包络`40×20×10 mm`；局部接口尺寸仍为结构识别假设。

## E02 OV5647-62相机

- Seeed官方商品页：<https://www.seeedstudio.com/OV5647-69-1-FOV-Camera-module-for-Raspberry-Pi-3B-4B-p-5484.html>
- 公开页面确认：500万像素、2592×1944、62°视场角、4个螺钉孔、可调3.6 mm焦距镜头。
- 项目记录采用已确认包络`25×23×9 mm`；页面未给出可靠孔径和孔距，因此本版不建立安装孔。

## E03 XIAO ESP32-C3

- Seeed官方Wiki：<https://wiki.seeedstudio.com/XIAO_ESP32C3_Getting_Started/>
- 官方规格确认平面尺寸`21×17.8 mm`，并提供官方DXF、底部焊盘数据和第三方3D模型入口。
- 项目记录未确认总厚；本版器件高度仅用于布局。

## E04叠装总成

- Grove Vision AI V2官方教程明确支持XIAO ESP32-C3，并通过双排插座/接口连接。
- 当前叠装坐标和高度属于工程假设，必须在实物插接后复测。

## E05 SYN6288语音模块

- SYN6288芯片数据手册：<https://leap.tardate.com/audio/speechsynthesis/syn6288module/assets/SYN6288_Manual_en.pdf>
- 数据手册确认UART控制、9600/19200/38400波特率以及语音输出/扬声器参考电路。
- 成品模块外形具有供应商差异；本项目采用用户已确认的PCB平面尺寸`20×22 mm`，厚度和3.5 mm插头包络待实测。

## E06 Ø13 mm扬声器

- 当前尚未记录扬声器的供应商、料号或可追溯数据手册，因此不把任一网上同直径产品的厚度、阻抗和功率参数套用到本项目。
- 本项目仅采用用户已确认的外径`Ø13 mm`；SolidWorks布局模型暂用`4.0 mm`总厚，背部磁体、振膜参考面和焊盘位置均为显式工程假设。
- 取得实物后应回测总厚、磁体直径、焊盘/导线方向、阻抗及额定功率，再更新模型。

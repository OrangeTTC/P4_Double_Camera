### rev.322
    阿里云改用AWS协议
    STATUS_UPDATESERVICE 可获取云存服务类型
    尚云p2p每次发送时都检查发送缓冲区

### rev.320
    Repair: 新购wxvoip服务没有立即生效

### rev.318
    加大获取能力集时的缓冲区
    Repair: 上传云文件没有重传(开启后备无效), rev217(b14fac) 引入

### rev.316
    支持 KLM(伴读宝)
    315 部分平台webrtc库没有更新

### rev.314
    用户文件下载分开成查询和下载两个接口

### rev.310
    修改221引入的访问p2p通道6的锁无效(越界)的问题。该问题会导致ios卡回放崩溃

### rev.221
    修复造成taskq "lack of slot" 的问题。该错误会导致云存有文件上传但无上报

### rev.219
    1. 增加 telnet on p2p tunnel 功能
    2. 更新云存统计相关
    Repair: 
        * TciSetKeyVideoTime() 在没有事件时也会触发录像
        * 之前引入的卡回放network_busy重传会一直失败

### rev.216
    修复215直连崩溃问题
    oss和流量统计上报


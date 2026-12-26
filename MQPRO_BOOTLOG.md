# MangoPi MQ Pro 부팅 로그

Linux까지 부팅한 뒤 SSH로 이번 부팅의 UART 출력을 확인한다.
U-Boot 업데이트 후 실행 버전, 부팅 장치, GRUB의 커널 선택을 확인하는 용도다.
Linux에 도달하지 못한 장애는 UART로 진단한다.

## 진행 상황

| 단계 | 대상 | 상태 |
|---|---|---|
| 1 | U-Boot 후반부와 GRUB EFI 콘솔 | MQ Pro 1GB에서 확인 |
| 2 | OpenSBI | MQ Pro 1GB에서 확인 |
| 3 | SPL | MQ Pro 1GB에서 재부팅 확인 |

모든 단계를 실기기에서 검증한 뒤 Armbian에 한 번에 반영한다.
U-Boot 버전 갱신과 로그 기능은 별도로 관리한다.

## 조회

~~~sh
tr -d '\0' </proc/device-tree/chosen/u-boot,version
echo
uname -r
sudo cat /sys/fs/pstore/console-ramoops-0 | cat -v
~~~

GRUB 메뉴에는 화면 제어 문자가 포함된다.
파일이 없으면 다음 명령으로 pstore 등록과 systemd 보관 여부를 확인한다.

~~~sh
sudo cat /sys/module/pstore/parameters/backend
sudo journalctl -b -k --no-pager | grep -Ei 'pstore|ramoops'
sudo ls -l /sys/fs/pstore/ /var/lib/systemd/pstore/
~~~

보관본은 이번 부팅의 로그인지 확인한다. 공개 전 원본 로그의 민감한 정보를 제거한다.

## 브랜치 선택

| 저장소 | 브랜치 | 기준 | 기능 |
|---|---|---|---|
| khaliforce/u-boot | `feature/mqpro-uboot-bootlog` | `port/mangopi-mq-v2027.01` | U-Boot 본체와 GRUB, OpenSBI 로그 인계 |
| khaliforce/u-boot | `feature/mqpro-spl-bootlog` | `feature/mqpro-uboot-bootlog` | SPL 로그와 통합 문서 |
| khaliforce/opensbi | `feature/mqpro-opensbi-bootlog` | `v1.9` | OpenSBI 로그와 SPL 로그 인계 |

전체 로그를 보려면 U-Boot의 SPL 브랜치와 OpenSBI의 기능 브랜치를 함께 빌드한다.
SPL 출력이 필요 없으면 U-Boot 본체 브랜치를 사용한다.
기본 OpenSBI 1.9를 사용하면 U-Boot 후반부와 GRUB 출력만 남는다.

## 1단계 — U-Boot 본체와 GRUB

- `mangopi_mq_pro_defconfig`에서 `CONFIG_MQPRO_BOOTLOG=y`를 사용한다.
- `board_early_init_r()`부터 UART 출력을 저장한다. U-Boot 본체의 초기 배너는 제외한다.
- GRUB이 U-Boot EFI 콘솔로 보낸 메시지도 수집한다.
- OS 인계 시 `board_quiesce_devices()`에서 기록을 중지한다. U-Boot 대화형 프롬프트 진입 전에도 중지한다.
- UART 입력은 수집하지 않는다. 화면에 표시된 텍스트는 기록될 수 있다.

## 2단계 — OpenSBI와 공통 버퍼

MQ Pro의 부팅용 DTB가 `/chosen/widora,mqpro-bootlog`로 주소, 크기, 준비 상태를 전달한다.
OpenSBI는 유효한 SPL 기록을 유지하고 배너부터 UART 출력을 이어 쓴다.
U-Boot는 주소와 크기, 준비 상태, 헤더를 확인하고 이어 쓴다.
이전 OpenSBI를 사용하면 U-Boot가 별도 버퍼를 할당해 1단계처럼 동작한다.

시험한 MQ Pro 메모리 배치에서 로그는 `0x4c000000`부터 64KiB를 사용한다.
Linux에는 예약 영역만 전달한다. 로그는 pstore 콘솔 형식으로 RAM에 남는다.
헤더 12바이트를 제외한 용량은 65,524바이트다. 가득 차면 오래된 문자부터 덮어쓴다.

Zero2에서 실제 부팅용 DTB와 모의 메모리 할당기로 인계 동작을 시험했다.
정상 이어 쓰기, 미지원 펌웨어, 예약 실패, 속성 누락, 잘못된 크기와 헤더를 확인했다.

## 3단계 — SPL

- `CONFIG_SPL_MQPRO_BOOTLOG`는 MQ Pro의 pstore 기능을 켜면 기본으로 활성화된다.
- SPL은 UART에 전송한 마지막 4KiB를 SRAM에 보관한다. UART 초기화 이전은 제외한다.
- SPL은 DRAM 초기화 후 64KiB 공통 버퍼로 옮긴다.
- 부팅 DTB의 `/chosen/widora,mqpro-spl-log-size`는 이번 부팅의 SPL 로그 길이를 전달한다.
- OpenSBI는 길이와 헤더가 일치하면 이어 쓴다. 그 외에는 새 로그를 시작한다.
- U-Boot 본체는 기존처럼 재배치 후부터 기록한다. 본체 초기 배너는 포함하지 않는다.

Zero2에서 0, 1, 4095, 4096, 4097, 10000바이트 입력으로 순환 버퍼를 검사했다.
잘못된 헤더와 길이, 메모리 부족, SPL 속성이 없는 경우도 검사했다.

## 실기기 검증 기록

2026-12-26에 Zero2에서 빌드하고 MangoPi MQ Pro 1GB에서 재부팅을 시험했다.
Linux 7.3.11-edge-d1과 OpenSBI 1.9를 사용했다.

| U-Boot 시험 버전 | pstore 크기 | 확인한 출력 |
|---|---:|---|
| `2027.01-rc5-mqpro-bootlog-zero2` | 761바이트 | MMC, USB, SD 검색 |
| `2027.01-rc5-mqpro-grublog-zero2` | 4,020바이트 | 위 출력과 GRUB 2.12, Linux 7.3.11-edge-d1 선택, initramfs 로딩 |
| `2027.01-rc5-mqpro-sbilog-zero2` | 6,815바이트 | OpenSBI v1.9-mqpro-bootlog, U-Boot 후반부, GRUB |
| `2027.01-rc5-mqpro-spllog-zero2` | 7,549바이트 | SPL, DRAM 검사, OpenSBI, U-Boot 후반부, GRUB |

두 번째와 세 번째 시험은 기존 SPL을 유지하고 FIT만 교체했다.
세 번째 시험에서는 OpenSBI 배너, 부팅 HART 번호, MMC 검색, GRUB, Linux 선택과 initramfs 로딩을 순서대로 확인했다.
각 표식은 한 번씩 나타났다. Linux 커널과 설정은 바꾸지 않았다.
네 번째 시험에서는 SPL과 FIT를 함께 교체했다. SPL 크기는 90,112바이트다.
DRAM 792MHz, 1024MB, 메모리 검사 통과와 MMC 부팅을 확인했다.
SPL 배너부터 GRUB의 initramfs 로딩까지 주요 표식이 순서대로 한 번씩 나타났다.
전원 재인가와 실기기 UART 원문 대조는 아직 진행하지 않았다.

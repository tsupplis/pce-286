; 8088 ROM for an isolated TAP link. Resolve the host at 192.0.2.1
; from 192.0.2.2, then validate its unicast ARP reply through the NIC.
; SPDX-License-Identifier: GPL-2.0-or-later
cpu 8086
bits 16
org 0

%macro wr 2
	mov dx, 300h + %1
	mov al, %2
	out dx, al
%endmacro

start:
	cli
	cld
	mov ax, cs
	mov ds, ax
	xor ax, ax
	mov es, ax
	wr 0, 21h
	wr 14, 48h              ; byte transfers
	wr 1, 46h
	wr 2, 80h
	wr 3, 46h
	wr 0, 61h
	mov si, guest
	mov dx, 301h
	mov cx, 6
.mac:
	lodsb
	out dx, al
	inc dx
	loop .mac
	wr 7, 47h
	wr 0, 22h               ; receive only unicast to our station

	wr 8, 0
	wr 9, 40h
	wr 10, 60
	wr 11, 0
	wr 0, 12h
	mov dx, 310h
	mov si, request
	mov cx, 60
.write:
	lodsb
	out dx, al
	loop .write
	wr 4, 40h
	wr 5, 60
	wr 6, 0
	wr 0, 26h
	mov bx, 2
	mov dx, 307h
.wait:
	in al, dx
	test al, 8              ; transmit error
	jnz .exit
	test al, 1
	jz .wait                ; host enforces timeout

	wr 8, 2                 ; start with ring length including FCS
	wr 9, 47h
	wr 10, 44
	wr 11, 0
	wr 0, 0ah
	mov dx, 310h
	mov di, 500h
	mov cx, 44
.read:
	in al, dx
	stosb
	loop .read
	inc bx
	cmp word [es:500h], 64
	jne .exit
	inc bx
	mov di, 502h
	mov si, guest
	mov cx, 6
	repe cmpsb
	jne .exit
	add di, 6               ; skip host MAC
	mov si, reply_type
	mov cx, 10
	repe cmpsb
	jne .exit
	add di, 6               ; skip host MAC
	mov si, reply_addresses
	mov cx, 14
	repe cmpsb
	jne .exit
	xor bx, bx              ; only a fully validated reply returns success
.exit:
	mov ax, 0101h
	db 0d5h, 0              ; PCE abort with result in BX
	hlt

request:
	times 6 db 0ffh
guest:	db 2, 50h, 43h, 45h, 0, 1
	db 8, 6, 0, 1, 8, 0, 6, 4, 0, 1
	db 2, 50h, 43h, 45h, 0, 1, 192, 0, 2, 2
	times 6 db 0
	db 192, 0, 2, 1
	times 60-($-request) db 0

reply_type:
	db 8, 6, 0, 1, 8, 0, 6, 4, 0, 2
reply_addresses:
	db 192, 0, 2, 1, 2, 50h, 43h, 45h, 0, 1, 192, 0, 2, 2
	times 0fff0h-($-$$) db 0ffh
	jmp 0f000h:start
	times 10000h-($-$$) db 0ffh

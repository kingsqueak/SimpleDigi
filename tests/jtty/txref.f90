! Reference for SimpleDigi's JTTY transmit (S6b): for each input line
! "profile final f0 message", WSJT-X's genjtty_text_c and gen_jttywave
! (icmplx 0, 12000 Hz, nsps 384, bt 2) as Jtty::Encoder::renderTransmitTones
! uses them. Prints the rewritten message, frame starts, frames and tones;
! appends the float32 wave to wave.bin.
program txref
  use iso_c_binding
  implicit none
  interface
     subroutine genjtty_text_c(msg,exchange_profile,is_final,itone,nsym,frames,nframes, &
          frame_starts,status) bind(C,name='genjtty_text_c')
       use iso_c_binding, only: c_char,c_int
       character(kind=c_char), intent(inout) :: msg(80)
       integer(c_int), value, intent(in) :: exchange_profile,is_final
       integer(c_int), intent(out) :: itone(59*16),nsym
       character(kind=c_char), intent(out) :: frames(34*16)
       integer(c_int), intent(out) :: nframes,frame_starts(16),status
     end subroutine
  end interface
  character(len=200) :: line
  character(kind=c_char) :: msg(80), frames(34*16)
  integer(c_int) :: itone(59*16), nsym, nframes, starts(16), status
  integer :: profile, final, ios, i, nwave, k
  real :: f0, bt, fs
  real, allocatable :: wave(:)
  complex, allocatable :: cw(:)
  character(len=80) :: text
  open(20,file='wave.bin',access='stream',status='replace')
  do
     read(*,'(a)',iostat=ios) line
     if(ios.ne.0) exit
     read(line,*) profile, final, f0
     ! message: after the third blank-separated field
     k=0
     do i=1,3
        k=k+1
        do while(line(k:k).eq.' ')
           k=k+1
        enddo
        do while(line(k:k).ne.' ')
           k=k+1
        enddo
     enddo
     text=line(k+1:)
     do i=1,80
        msg(i)=text(i:i)
     enddo
     call genjtty_text_c(msg,profile,final,itone,nsym,frames,nframes,starts,status)
     do i=1,80
        text(i:i)=msg(i)
     enddo
     write(*,'(a,i0,a,i0,a,a,a)') 'status ',status,' frames ',nframes,' msg "',trim(text),'"'
     write(*,'(a,16i4)') 'starts',starts(1:max(nframes,1))
     do i=1,nframes
        write(*,'(a,34a1)') 'frame ',frames(34*(i-1)+1:34*i)
     enddo
     write(*,'(a,i0)') 'nsym ',nsym
     if(nsym.gt.0) then
        write(*,'(59i1)') itone(1:nsym)
        nwave=384*nsym
        allocate(wave(nwave),cw(nwave))
        bt=2.0; fs=12000.0
        call gen_jttywave(itone,nsym,384,bt,fs,f0,cw,wave,0,nwave)
        write(20) wave(1:nwave)
        deallocate(wave,cw)
     endif
  enddo
  close(20)
end program txref

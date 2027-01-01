// camera — Windows Media Foundation device enumeration and RGB32 frame capture.
#include <cppux/abi/syslib.hpp>
#include <mfapi.h>
#include <mferror.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <wrl/client.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>
#include <mutex>
#include <string>
#include <vector>

using namespace cppux::abi;
using namespace cppux::sys;
using Microsoft::WRL::ComPtr;

namespace {
class com_scope {
  bool uninitialize_=false;
public:
  com_scope(){
    HRESULT hr=CoInitializeEx(nullptr,COINIT_MULTITHREADED);
    uninitialize_=SUCCEEDED(hr);
    if(FAILED(hr)&&hr!=RPC_E_CHANGED_MODE) throw hr;
  }
  ~com_scope(){ if(uninitialize_) CoUninitialize(); }
};

HRESULT media_foundation_start(){
  static std::once_flag once;
  static HRESULT result=E_FAIL;
  std::call_once(once,[]{ result=MFStartup(MF_VERSION,MFSTARTUP_FULL); });
  return result;
}

std::string hr_message(const char* operation,HRESULT hr){
  char text[32]{};
  snprintf(text,sizeof text,"0x%08lx",static_cast<unsigned long>(hr));
  return std::string(operation)+" failed ("+text+")";
}

struct device_info { std::string id,name; };
HRESULT enumerate_devices(std::vector<device_info>& devices){
  HRESULT hr=media_foundation_start();
  if(FAILED(hr)) return hr;
  ComPtr<IMFAttributes> attributes;
  hr=MFCreateAttributes(&attributes,1);
  if(FAILED(hr)) return hr;
  hr=attributes->SetGUID(MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE,
                         MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE_VIDCAP_GUID);
  if(FAILED(hr)) return hr;
  IMFActivate** activations=nullptr;
  UINT32 count=0;
  hr=MFEnumDeviceSources(attributes.Get(),&activations,&count);
  if(FAILED(hr)) return hr;
  for(UINT32 i=0;i<count;++i){
    ComPtr<IMFActivate> activation;
    activation.Attach(activations[i]);
    WCHAR* id=nullptr;
    WCHAR* name=nullptr;
    UINT32 id_length=0,name_length=0;
    HRESULT id_hr=activation->GetAllocatedString(
      MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE_VIDCAP_SYMBOLIC_LINK,&id,&id_length);
    HRESULT name_hr=activation->GetAllocatedString(
      MF_DEVSOURCE_ATTRIBUTE_FRIENDLY_NAME,&name,&name_length);
    if(SUCCEEDED(id_hr)&&id&&SUCCEEDED(name_hr)&&name){
      devices.push_back({narrow(std::wstring(id,id_length)),
                         narrow(std::wstring(name,name_length))});
    }
    CoTaskMemFree(id);
    CoTaskMemFree(name);
  }
  CoTaskMemFree(activations);
  return S_OK;
}

value device_list(){
  try{
    com_scope com;
    std::vector<device_info> found;
    HRESULT hr=enumerate_devices(found);
    if(FAILED(hr)) return ioerr(hr_message("MFEnumDeviceSources",hr));
    value out=value::array();
    for(const auto& device:found)
      out.push(rec({{"id",value(device.id)},{"name",value(device.name)}}));
    return out;
  }catch(HRESULT hr){
    return ioerr(hr_message("CoInitializeEx",hr));
  }
}

struct camera {
  std::mutex mutex;
  ComPtr<IMFMediaSource> source;
  ComPtr<IMFSourceReader> reader;
  UINT32 width=0,height=0;
  LONG stride=0;
  bool closed=false;

  HRESULT close(){
    HRESULT com_result=CoInitializeEx(nullptr,COINIT_MULTITHREADED);
    bool uninitialize=SUCCEEDED(com_result);
    HRESULT shutdown_result=S_OK;
    {
      std::lock_guard<std::mutex> lock(mutex);
      if(!closed){
        closed=true;
        reader.Reset();
        if(source){
          shutdown_result=source->Shutdown();
          source.Reset();
        }
      }
    }
    if(uninitialize) CoUninitialize();
    if(FAILED(com_result)&&com_result!=RPC_E_CHANGED_MODE) return com_result;
    return shutdown_result;
  }
  ~camera(){ close(); }
};

camera* handle(const value& v){
  return v.is_handle()?static_cast<camera*>(v.handle_ptr().get()):nullptr;
}

value open_camera(const std::string& requested_id,int requested_width,int requested_height){
  try{
    com_scope com;
    std::vector<device_info> found;
    HRESULT hr=enumerate_devices(found);
    if(FAILED(hr)) return ioerr(hr_message("MFEnumDeviceSources",hr));
    if(found.empty()) return notfound("camera: no Media Foundation video devices");
    const device_info* selected=nullptr;
    if(requested_id.empty()) selected=&found.front();
    else for(const auto& device:found)
      if(device.id==requested_id){ selected=&device; break; }
    if(!selected) return notfound("camera: device "+requested_id);

    ComPtr<IMFAttributes> attributes;
    hr=MFCreateAttributes(&attributes,2);
    if(FAILED(hr)) return ioerr(hr_message("MFCreateAttributes",hr));
    hr=attributes->SetGUID(MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE,
                           MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE_VIDCAP_GUID);
    if(SUCCEEDED(hr))
      hr=attributes->SetString(MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE_VIDCAP_SYMBOLIC_LINK,
                               widen(selected->id).c_str());
    if(FAILED(hr)) return ioerr(hr_message("configure camera source",hr));

    auto capture=std::make_shared<camera>();
    hr=MFCreateDeviceSource(attributes.Get(),&capture->source);
    if(FAILED(hr)) return ioerr(hr_message("MFCreateDeviceSource",hr));
    hr=MFCreateSourceReaderFromMediaSource(capture->source.Get(),nullptr,&capture->reader);
    if(FAILED(hr)) return ioerr(hr_message("MFCreateSourceReaderFromMediaSource",hr));

    UINT32 width=0,height=0;
    double best_distance=std::numeric_limits<double>::max();
    for(DWORD index=0;;++index){
      ComPtr<IMFMediaType> native_type;
      hr=capture->reader->GetNativeMediaType(
        MF_SOURCE_READER_FIRST_VIDEO_STREAM,index,&native_type);
      if(hr==MF_E_NO_MORE_TYPES) break;
      if(FAILED(hr)) return ioerr(hr_message("GetNativeMediaType",hr));
      GUID major{};
      if(FAILED(native_type->GetGUID(MF_MT_MAJOR_TYPE,&major))||!IsEqualGUID(major,MFMediaType_Video))
        continue;
      UINT32 native_width=0,native_height=0;
      if(FAILED(MFGetAttributeSize(native_type.Get(),MF_MT_FRAME_SIZE,
                                   &native_width,&native_height))) continue;
      double dx=double(native_width)-requested_width;
      double dy=double(native_height)-requested_height;
      double distance=dx*dx+dy*dy;
      if(distance<best_distance){
        best_distance=distance;
        width=native_width;
        height=native_height;
      }
    }
    if(!width||!height){ width=UINT32(requested_width); height=UINT32(requested_height); }

    ComPtr<IMFMediaType> output_type;
    hr=MFCreateMediaType(&output_type);
    if(FAILED(hr)) return ioerr(hr_message("MFCreateMediaType",hr));
    hr=output_type->SetGUID(MF_MT_MAJOR_TYPE,MFMediaType_Video);
    if(SUCCEEDED(hr)) hr=output_type->SetGUID(MF_MT_SUBTYPE,MFVideoFormat_RGB32);
    if(SUCCEEDED(hr)) hr=output_type->SetUINT32(MF_MT_INTERLACE_MODE,MFVideoInterlace_Progressive);
    if(SUCCEEDED(hr)) hr=MFSetAttributeSize(output_type.Get(),MF_MT_FRAME_SIZE,width,height);
    if(SUCCEEDED(hr))
      hr=capture->reader->SetCurrentMediaType(
        MF_SOURCE_READER_FIRST_VIDEO_STREAM,nullptr,output_type.Get());
    if(FAILED(hr)) return unsupported(hr_message("configure RGB32 camera output",hr));

    ComPtr<IMFMediaType> current_type;
    hr=capture->reader->GetCurrentMediaType(
      MF_SOURCE_READER_FIRST_VIDEO_STREAM,&current_type);
    if(FAILED(hr)) return ioerr(hr_message("GetCurrentMediaType",hr));
    hr=MFGetAttributeSize(current_type.Get(),MF_MT_FRAME_SIZE,
                          &capture->width,&capture->height);
    if(FAILED(hr)) return ioerr(hr_message("read camera frame size",hr));
    UINT32 stride=0;
    hr=current_type->GetUINT32(MF_MT_DEFAULT_STRIDE,&stride);
    if(SUCCEEDED(hr)) capture->stride=static_cast<LONG>(stride);
    else{
      hr=MFGetStrideForBitmapInfoHeader(MFVideoFormat_RGB32,capture->width,&capture->stride);
      if(FAILED(hr)) return ioerr(hr_message("calculate RGB32 stride",hr));
    }
    if(std::abs(capture->stride)<LONG(capture->width*4))
      return ioerr("camera: invalid RGB32 frame stride");

    return ok({{"handle",value::box(capture)},
               {"width",value(double(capture->width))},
               {"height",value(double(capture->height))}});
  }catch(HRESULT hr){
    return ioerr(hr_message("CoInitializeEx",hr));
  }
}

value frame(camera* capture){
  try{
    com_scope com;
    std::lock_guard<std::mutex> lock(capture->mutex);
    if(capture->closed||!capture->reader) return ioerr("camera: capture session is closed");
    DWORD stream_index=0,flags=0;
    LONGLONG timestamp=0;
    ComPtr<IMFSample> sample;
    HRESULT hr=capture->reader->ReadSample(
      MF_SOURCE_READER_FIRST_VIDEO_STREAM,0,&stream_index,&flags,&timestamp,&sample);
    if(FAILED(hr)) return ioerr(hr_message("ReadSample",hr));
    if(flags&MF_SOURCE_READERF_ENDOFSTREAM) return ioerr("camera: capture stream ended");
    if(!sample) return timeout("camera: Media Foundation returned no frame");

    ComPtr<IMFMediaBuffer> buffer;
    hr=sample->ConvertToContiguousBuffer(&buffer);
    if(FAILED(hr)) return ioerr(hr_message("ConvertToContiguousBuffer",hr));
    BYTE* bytes=nullptr;
    DWORD maximum=0,current=0;
    hr=buffer->Lock(&bytes,&maximum,&current);
    if(FAILED(hr)) return ioerr(hr_message("lock camera frame",hr));
    const size_t row_bytes=size_t(capture->width)*4;
    const size_t pitch=size_t(std::abs(capture->stride));
    if(!bytes||pitch<row_bytes||current<pitch*capture->height){
      buffer->Unlock();
      return ioerr("camera: RGB32 sample buffer is smaller than its dimensions");
    }

    value data=value::array();
    for(UINT32 y=0;y<capture->height;++y){
      UINT32 source_y=capture->stride<0?capture->height-1-y:y;
      const BYTE* row=bytes+size_t(source_y)*pitch;
      for(UINT32 x=0;x<capture->width;++x){
        const BYTE* pixel=row+size_t(x)*4;
        data.push(value(double(pixel[2])));
        data.push(value(double(pixel[1])));
        data.push(value(double(pixel[0])));
        data.push(value(255.0));
      }
    }
    buffer->Unlock();
    return rec({{"width",value(double(capture->width))},
                {"height",value(double(capture->height))},
                {"data",data}});
  }catch(HRESULT hr){
    return ioerr(hr_message("CoInitializeEx",hr));
  }
}

value call(std::string_view method,const value* args,size_t count){
  if(method=="devices") return device_list();
  if(method=="open"){
    if(!granted("camera")) return require_grant("camera",method);
    if(count<1) return invalid("open: (device_id[, width, height])");
    int width=count>1?int(args[1].as_num(640)):640;
    int height=count>2?int(args[2].as_num(480)):480;
    if(width<=0||height<=0||width>8192||height>8192)
      return invalid("open: width and height must be between 1 and 8192");
    return open_camera(args[0].as_str(),width,height);
  }
  if(method=="frame"){
    if(!granted("camera")) return require_grant("camera",method);
    if(count<1) return invalid("frame: (handle)");
    camera* capture=handle(args[0]);
    return capture?frame(capture):invalid("frame: bad handle");
  }
  if(method=="close"){
    if(count<1) return invalid("close: (handle)");
    if(camera* capture=handle(args[0])){
      HRESULT hr=capture->close();
      if(FAILED(hr)) return ioerr(hr_message("camera close",hr));
    }
    return ok();
  }
  return unsupported(method);
}

bool probe(){
  value available=device_list();
  return available.is_arr()&&!available.as_arr().empty();
}
} // namespace

void cppux_sys_register_camera_win(cppux::sys::facade& fx){
  fx.add({"Media Foundation",probe,call,nullptr,[]{return rec({
    {"capture",value("Media Foundation Source Reader")},
    {"format",value("RGB32->RGBA")},
    {"grant",value(granted("camera"))}
  });}});
}

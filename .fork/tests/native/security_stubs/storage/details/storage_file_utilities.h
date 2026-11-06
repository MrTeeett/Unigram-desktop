#pragma once
#include <QtCore/QBuffer>
#include <QtCore/QDataStream>
#include <QtCore/QFile>
#include <QtCore/QSaveFile>
namespace Storage::details {
struct FileReadDescriptor { QByteArray data; QBuffer buffer; QDataStream stream; };
inline bool ReadFile(FileReadDescriptor &result, const QString &name, const QString &path) {
 QFile file(path+name+'s'); if(!file.open(QIODevice::ReadOnly)) return false;
 result.data=file.readAll();result.buffer.setBuffer(&result.data);result.buffer.open(QIODevice::ReadOnly);
 result.stream.setDevice(&result.buffer);result.stream.setVersion(QDataStream::Qt_5_1);return true;
}
class FileWriteDescriptor {
public:
 FileWriteDescriptor(const QString &name,const QString &path,bool):_path(path+name+'s'),_stream(&_data,QIODevice::WriteOnly) { _stream.setVersion(QDataStream::Qt_5_1); }
 void writeData(const QByteArray &value) { _stream<<value; }
 bool finish() {
  if (_finished) return _result;
  _finished = true;
  QSaveFile file(_path);
  return _result = file.open(QIODevice::WriteOnly) && file.write(_data) == _data.size() && file.commit();
 }
 ~FileWriteDescriptor() { finish(); }
private:
 bool _finished = false, _result = false;
 QString _path; QByteArray _data; QDataStream _stream;
};
}
